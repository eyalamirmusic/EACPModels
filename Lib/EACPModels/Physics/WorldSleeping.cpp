#include "World.h"

#include "Rotations.h"

#include <algorithm>
#include <cassert>

namespace EACPModels::Physics
{
namespace
{
// A kinematic body slower than this is one that stands, but for rounding.
constexpr auto standingSpeed = 1e-4f;

bool isPulling(const Guide& guide)
{
    return guide.stiffness > 0.f || guide.damping > 0.f || guide.turnStiffness > 0.f
           || guide.turnDamping > 0.f;
}

bool isPulling(const Joint& joint)
{
    return joint.drive.stiffness > 0.f || joint.drive.damping > 0.f
           || joint.anchorVelocity != Vec3 {};
}

bool isStanding(const Body& body)
{
    return length(body.velocity) <= standingSpeed
           && length(body.angularVelocity) <= standingSpeed;
}
} // namespace

bool World::isAsleep(BodyId id) const
{
    return hasBody(id) && rests[indexOf(id)].isAsleep();
}

void World::wake(BodyId id)
{
    assert(hasBody(id));
    auto& rest = rests[indexOf(id)];
    rest.stillFor = 0.f;

    if (rest.isAsleep())
        wakeGroup(rest.group);
}

void World::wakeGroup(BodyId group)
{
    for (int i = 0; i < rests.size(); ++i)
    {
        auto& rest = rests[i];
        if (rest.group != group)
            continue;

        rest.group = noBody;
        rest.stillFor = 0.f;
        woken.add(i);
    }

    std::erase_if(restingContacts.getVector(),
                  [this](const Contact& contact)
                  { return !isAsleep(contact.a) && !isAsleep(contact.b); });
}

void World::wakeThoseRestingOn(BodyId id)
{
    auto sleepers = Vector<BodyId> {};
    for (auto& contact: restingContacts)
    {
        if (contact.a == id || contact.b == id)
            sleepers.add(contact.a == id ? contact.b : contact.a);
    }

    for (auto sleeper: sleepers)
        if (isAsleep(sleeper))
            wake(sleeper);
}

void World::wakeEndsOf(const Joint& joint)
{
    for (auto id: {joint.a.body, joint.b.body})
        if (hasBody(id))
            wake(id);
}

// Notes what may sleep at all, and what the caller has moved since the last step
// or set moving.
void World::noteWhatIsFree()
{
    for (int i = 0; i < bodies.size(); ++i)
    {
        auto& body = bodies[i];
        auto& rest = rests[i];
        auto isSetMoving = body.kinematic
                               ? !isStanding(body)
                               : body.velocity != rest.velocity
                                     || body.angularVelocity != rest.angularVelocity;

        rest.isFree = settings.sleep.enabled && body.canSleep && !body.kinematic
                      && !isPulling(guides[i]);
        rest.hasBeenMoved = isSetMoving || body.placement != rest.placement;

        if (rest.hasBeenMoved)
            rest.stillFor = 0.f;
    }

    for (auto& joint: joints)
    {
        if (!isPulling(joint))
            continue;

        for (auto end: {indexOfEnd(joint.a), indexOfEnd(joint.b)})
            if (end < bodies.size())
                rests[end].isFree = false;
    }
}

bool World::isDisturbing(int index) const
{
    if (index >= bodies.size())
        return false;

    return bodies[index].kinematic ? rests[index].hasBeenMoved
                                   : !rests[index].isAsleep();
}

bool World::isAnythingAwake() const
{
    for (int i = 0; i < bodies.size(); ++i)
        if (isDisturbing(i))
            return true;

    return false;
}

int World::findDisturbedSleeper() const
{
    for (int i = 0; i < rests.size(); ++i)
        if (rests[i].isAsleep() && (rests[i].hasBeenMoved || !rests[i].isFree))
            return i;

    auto disturbedOf = [this](int a, int b)
    {
        auto sleeps = [this](int index)
        { return index < rests.size() && rests[index].isAsleep(); };

        if (sleeps(a) && isDisturbing(b))
            return a;

        return sleeps(b) && isDisturbing(a) ? b : -1;
    };

    for (auto& contact: restingContacts)
    {
        auto b = contact.b == noBody ? bodies.size() : indexOf(contact.b);
        auto disturbed = disturbedOf(indexOf(contact.a), b);
        if (disturbed >= 0)
            return disturbed;
    }

    for (auto& joint: joints)
    {
        auto disturbed = disturbedOf(indexOfEnd(joint.a), indexOfEnd(joint.b));
        if (disturbed >= 0)
            return disturbed;
    }

    return -1;
}

void World::wakeDisturbed()
{
    noteWhatIsFree();

    for (auto sleeper = findDisturbedSleeper(); sleeper >= 0;
         sleeper = findDisturbedSleeper())
        wakeGroup(rests[sleeper].group);

    woken.clear();
}

// Wakes what something moving has run into since the substep began, and lets it
// catch up. Returns whether there was any.
bool World::wakeTouched(float seconds)
{
    for (auto& [a, b, staticShape, constraint, patchMiddle]: active)
    {
        auto isBetweenAwake =
            staticShape >= 0 || !(rests[a].isAsleep() || rests[b].isAsleep());

        if (isBetweenAwake || overlapOf(constraint, moving[a], moving[b]) <= 0.f)
            continue;

        for (auto index: {a, b})
            if (rests[index].isAsleep())
                wakeGroup(rests[index].group);
    }

    if (woken.empty())
        return false;

    for (auto index: woken)
    {
        moving[index] = startMoving(bodies[index]);
        applyForces(index, seconds);
        predictMovement(moving[index], seconds);
    }

    woken.clear();
    findJoints();
    return true;
}

void World::measureStillness(float seconds)
{
    auto& limits = settings.sleep;

    for (int i = 0; i < bodies.size(); ++i)
    {
        auto& body = bodies[i];
        auto& rest = rests[i];
        rest.placement = body.placement;
        rest.velocity = body.velocity;
        rest.angularVelocity = body.angularVelocity;
        rest.stillFor += seconds;

        if (rest.isAsleep())
            continue;

        auto moved = length(body.placement.position - rest.stillAt.position);
        auto turned = length(
            rotationBetween(rest.stillAt.orientation, body.placement.orientation));

        auto furthestPoint = moved + turned * radiusOf(body.shape);

        if (furthestPoint > limits.speed * limits.after)
        {
            rest.stillAt = body.placement;
            rest.stillFor = 0.f;
        }
    }
}

int World::groupRootOf(int index)
{
    while (groupParents[index] != index)
    {
        groupParents[index] = groupParents[groupParents[index]];
        index = groupParents[index];
    }

    return index;
}

void World::joinGroups(int a, int b)
{
    if (a >= bodies.size() || b >= bodies.size())
        return;

    if (bodies[a].kinematic || bodies[b].kinematic)
    {
        auto& rest = rests[bodies[a].kinematic ? b : a];
        if (rests[bodies[a].kinematic ? a : b].hasBeenMoved)
            rest.stillFor = 0.f;
        return;
    }

    auto rootA = groupRootOf(a);
    auto rootB = groupRootOf(b);
    groupParents[std::max(rootA, rootB)] = std::min(rootA, rootB);
}

void World::findRestingGroups()
{
    groupParents.clear();
    for (int i = 0; i < bodies.size(); ++i)
        groupParents.add(i);

    for (auto& contact: contacts)
        if (contact.b != noBody)
            joinGroups(indexOf(contact.a), indexOf(contact.b));

    for (auto& joint: activeJoints)
        joinGroups(joint.a, joint.b);
}

void World::letRest()
{
    for (auto& rest: rests)
    {
        rest.hasJustFallenAsleep = false;
        if (!rest.isFree)
            rest.stillFor = 0.f;
    }

    findRestingGroups();

    for (auto& rest: rests)
        rest.groupStillFor = rest.stillFor;

    for (int i = 0; i < bodies.size(); ++i)
    {
        auto& known = rests[groupRootOf(i)].groupStillFor;
        known = std::min(known, rests[i].stillFor);
    }

    for (int i = 0; i < bodies.size(); ++i)
    {
        if (rests[i].isAsleep())
            continue;

        auto root = groupRootOf(i);
        rests[i].stillFor = rests[root].groupStillFor;
        if (rests[i].stillFor < settings.sleep.after)
            continue;

        rests[i].group = ids[root];
        rests[i].hasJustFallenAsleep = true;
        bodies[i].velocity = {};
        bodies[i].angularVelocity = {};
        rests[i].velocity = {};
        rests[i].angularVelocity = {};
    }

    for (auto& contact: contacts)
    {
        auto concerns = [this](BodyId id)
        { return id != noBody && rests[indexOf(id)].hasJustFallenAsleep; };

        if (!concerns(contact.a) && !concerns(contact.b))
            continue;

        restingContacts.add(contact);
        restingContacts.back().approachSpeed = 0.f;
    }
}
} // namespace EACPModels::Physics
