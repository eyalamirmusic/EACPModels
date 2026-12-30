#!/bin/bash
# Runs the configure command given as arguments, for the build directory
# "build". An attempt that is still running at the limit is recorded in the
# log and in configure-stall.txt, killed, and retried once from a clean
# directory. A command that fails by itself is not retried. Written for the
# bash 3.2 macOS ships, which also has no timeout command.

# Gives every background command its own process group, so it can be killed
# whole.
set -m

limit=${CONFIGURE_LIMIT_SECONDS:-300}
temp=${RUNNER_TEMP:-/tmp}
report=$temp/configure-stall.txt
section=$temp/configure-stall-section.txt
processes=$temp/configure-stall-processes.txt
started=$temp/configure-started

finishes_within()
{
    local deadline=$((SECONDS + $2))
    while kill -0 "$1" 2> /dev/null; do
        [ "$SECONDS" -lt "$deadline" ] || return 1
        sleep 1
    done
}

# record <title> <seconds> <command...>: a diagnostic that hangs is given up.
record()
{
    local title=$1 seconds=$2
    shift 2
    "$@" > "$section" 2>&1 &
    local pid=$!
    if ! finishes_within "$pid" "$seconds"; then
        kill -KILL -- "-$pid" 2> /dev/null
        echo "gave up after $seconds s" >> "$section"
    fi
    {
        echo "::group::[$(date -u +%T)] $title"
        cat "$section"
        echo "::endgroup::"
    } | tee -a "$report"
}

record_processes()
{
    record "Processes" 10 ps -axww -o pid,ppid,etime,%cpu,command
    cp "$section" "$processes"
}

# The processes under $1, itself included, from the last recorded table.
tree_of()
{
    awk -v root="$1" '
        { parent[$1] = $2 }
        END {
            tree[root]
            do {
                grew = 0
                for (pid in parent)
                    if (!(pid in tree) && (parent[pid] in tree)) {
                        tree[pid]
                        grew = 1
                    }
            } while (grew)
            for (pid in tree) print pid
        }' "$processes"
}

# The build service may not be a child of the attempt, so CI, whose machine is
# its own, also looks by name.
suspects()
{
    tree_of "$1" | awk -v ci="${GITHUB_ACTIONS:-}" '
        NR == FNR { tree[$1]; next }
        {
            name = $5
            sub(".*/", "", name)
            if (name ~ /^(cmake|xcodebuild|SWBBuildService)$/ \
                && (ci == "true" || $1 in tree)) print $1
        }' - "$processes" | head -n 6
}

# shellcheck disable=SC2329
sample_process()
{
    local sudo=
    [ "${GITHUB_ACTIONS:-}" != true ] || sudo="sudo -n"
    $sudo sample "$1" 2 -mayDie -file /dev/stdout | sed '/^Binary Images:/,$d'
}

record_stall()
{
    record_processes
    record "Memory" 10 vm_stat
    record "Swap and load" 10 sysctl vm.swapusage vm.loadavg
    local pid
    for pid in $(suspects "$1"); do
        record "Sample of process $pid" 15 sample_process "$pid"
    done
    record_processes
}

kill_attempt()
{
    # shellcheck disable=SC2046
    kill -KILL $(tree_of "$1") 2> /dev/null
    kill -KILL -- "-$1" 2> /dev/null
    if [ "${GITHUB_ACTIONS:-}" = true ]; then
        pkill -KILL -x 'xcodebuild|SWBBuildService'
    fi
    finishes_within "$1" 10 || echo "Process $1 survived the kill"
}

# Keeps the sample models the dependency cache restored. CPM takes any
# directory in its source cache as complete, so what this attempt put there
# goes as well.
clean_up()
{
    find build -mindepth 1 -maxdepth 1 ! -name Tests -exec rm -rf {} +
    if [ -d build/Tests ]; then
        find build/Tests -mindepth 1 -maxdepth 1 ! -name Assets -exec rm -rf {} +
    fi
    if [ -d "${CPM_SOURCE_CACHE:-}" ]; then
        find "$CPM_SOURCE_CACHE" -mindepth 2 -maxdepth 2 -newer "$started" \
            -exec rm -rf {} +
    fi
}

for attempt in 1 2; do
    touch "$started"
    "$@" &
    pid=$!

    if finishes_within "$pid" "$limit"; then
        wait "$pid"
        status=$?
        if [ "$attempt" = 2 ]; then
            echo "::warning::Configure stalled for $limit s and was retried (exit code $status); see the configure-stall artifact"
        fi
        exit "$status"
    fi

    echo "Configure attempt $attempt is still running after $limit s" | tee -a "$report"
    record_stall "$pid"
    kill_attempt "$pid"
    [ "$attempt" = 2 ] || clean_up
done

echo "::error::Configure stalled twice for $limit s; see the configure-stall artifact"
exit 1
