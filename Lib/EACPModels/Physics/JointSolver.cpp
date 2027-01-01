#include "JointSolver.h"

#include "Rotations.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Physics
{
namespace
{
constexpr auto fullTurn = 2.f * std::numbers::pi_v<float>;

float wrapAngle(float angle)
{
    return std::remainder(angle, fullTurn);
}

struct SwingTwist
{
    Vec3 swing;
    float twist = 0.f;

    Quat recombined() const
    {
        return fromRotationVector(swing) * fromRotationVector({twist, 0.f, 0.f});
    }
};

SwingTwist separate(const Quat& rotation)
{
    auto twist = normalize(Quat {rotation.x, 0.f, 0.f, rotation.w});
    auto swing = toRotationVector(rotation * twist.conjugate());
    return {.swing = {0.f, swing.y, swing.z},
            .twist = wrapAngle(2.f * std::atan2(twist.x, twist.w))};
}

Vec3 insideCone(const Vec3& swing, const BallLimits& limits)
{
    constexpr auto narrowest = 1e-3f;
    auto y = swing.y / std::max(limits.swingAboutY, narrowest);
    auto z = swing.z / std::max(limits.swingAboutZ, narrowest);
    auto reach = std::sqrt(y * y + z * z);
    return reach > 1.f ? swing / reach : swing;
}

SwingTwist nearestAllowed(const SwingTwist& pose, const BallLimits& limits)
{
    return {.swing = insideCone(pose.swing, limits),
            .twist = limits.twist.nearestTo(pose.twist)};
}

SwingTwist nearestAllowed(const SwingTwist& pose, const HingeLimits& limits)
{
    return {.swing = {}, .twist = limits.angle.nearestTo(pose.twist)};
}

SwingTwist nearestAllowed(const SwingTwist& pose, const JointLimits& limits)
{
    return std::visit([&](const auto& kind) { return nearestAllowed(pose, kind); },
                      limits);
}

Quat relativeFrame(const Joint& joint, const Quat& a, const Quat& b)
{
    return (a * joint.a.frame.orientation).conjugate()
           * (b * joint.b.frame.orientation);
}

// About world axes, what b's joint frame turns by to go from `now` to
// `wanted`, both seen from a's.
Vec3 worldRotation(const Joint& joint,
                   const Quat& a,
                   const Quat& now,
                   const Quat& wanted)
{
    return a * (joint.a.frame.orientation * rotationBetween(now, wanted));
}

Vec3 atMost(const Vec3& value, float longest)
{
    auto size = length(value);
    return size > longest ? value * (longest / size) : value;
}

Vec3 allButLast(const Vec3& rotation, float slack)
{
    auto angle = length(rotation);
    return angle > slack ? rotation * ((angle - slack) / angle) : Vec3 {};
}

Offsets anchorsOf(const Joint& joint, const MovingBody& a, const MovingBody& b)
{
    return {a.placement.orientation * joint.a.frame.position,
            b.placement.orientation * joint.b.frame.position};
}

// How a point of the body answers a push there.
Vec3 answerToPush(const MovingBody& body, const Vec3& offset, const Vec3& push)
{
    return push * body.inverseMass
           + cross(body.applyInverseInertia(cross(offset, push)), offset);
}

// The push, on b and against a, that parts the anchors at this speed.
Vec3 pushToPart(const MovingBody& a,
                const MovingBody& b,
                const Offsets& anchors,
                const Vec3& speed)
{
    auto answer = [&](const Vec3& push)
    { return answerToPush(a, anchors.a, push) + answerToPush(b, anchors.b, push); };

    auto x = answer({1.f, 0.f, 0.f});
    auto y = answer({0.f, 1.f, 0.f});
    auto z = answer({0.f, 0.f, 1.f});
    auto volume = dot(x, cross(y, z));
    if (volume <= 0.f)
        return {};

    return Vec3 {dot(speed, cross(y, z)),
                 dot(speed, cross(z, x)),
                 dot(speed, cross(x, y))}
           / volume;
}

// Closes the whole gap at once: a push straight along it would also move the
// anchors sideways, as a limb gives way more easily across than along itself.
void holdAnchors(const Joint& joint, MovingBody& a, MovingBody& b, float remaining)
{
    auto anchor = joint.a.frame.position - joint.anchorVelocity * remaining;
    auto offsets = Offsets {a.placement.orientation * anchor,
                            b.placement.orientation * joint.b.frame.position};
    auto apart = b.placement.position - a.placement.position + offsets.b - offsets.a;
    auto push = pushToPart(a, b, offsets, -apart);

    a.moveBy(push * -a.inverseMass);
    a.turnBy(-a.applyInverseInertia(cross(offsets.a, push)));
    b.moveBy(push * b.inverseMass);
    b.turnBy(b.applyInverseInertia(cross(offsets.b, push)));
}

struct AnchoredTurn
{
    Vec3 moveA;
    Vec3 spinA;
    Vec3 moveB;
    Vec3 spinB;
};

// A twist on b and against a, with the push at the anchors that keeps them
// together. Leaving that to holdAnchors would undo most of the turn when b is
// the light one, and overdo it when a is.
AnchoredTurn turnAboutAnchor(const MovingBody& a,
                             const MovingBody& b,
                             const Offsets& anchors,
                             const Vec3& twist)
{
    auto spinA = -a.applyInverseInertia(twist);
    auto spinB = b.applyInverseInertia(twist);
    auto parting = cross(spinB, anchors.b) - cross(spinA, anchors.a);
    auto push = pushToPart(a, b, anchors, -parting);
    return {.moveA = push * -a.inverseMass,
            .spinA = spinA - a.applyInverseInertia(cross(anchors.a, push)),
            .moveB = push * b.inverseMass,
            .spinB = spinB + b.applyInverseInertia(cross(anchors.b, push))};
}

// How fast a unit of twist about axis turns the two against each other.
float answerToTwist(const MovingBody& a,
                    const MovingBody& b,
                    const Offsets& anchors,
                    const Vec3& axis)
{
    auto turn = turnAboutAnchor(a, b, anchors, axis);
    return std::max(dot(turn.spinB - turn.spinA, axis), 0.f);
}

// How far a motor may take what it moves in one substep, less what is done
// already. A target that goes further itself may still be caught up with.
struct Allowance
{
    float along(const Vec3& direction) const
    {
        constexpr auto catchingUp = 0.25f;
        auto furthest = std::max(dot(wanted, direction) + furthestAlone * catchingUp,
                                 furthestAlone);
        return std::max(furthest - dot(done, direction), 0.f);
    }

    Vec3 done;
    Vec3 wanted;
    float furthestAlone = 1e6f;
};

// Turns b by rotation as seen from a. Turning it about its own centre instead
// would pull the anchors apart, and closing them again undo most of it.
void turnTogether(const Joint& joint,
                  MovingBody& a,
                  MovingBody& b,
                  const Vec3& rotation,
                  float softness,
                  const Allowance& allowed = {})
{
    auto angle = length(rotation);
    if (angle <= 0.f)
        return;

    auto axis = rotation / angle;
    auto anchors = anchorsOf(joint, a, b);
    auto inverseMass = answerToTwist(a, b, anchors, axis);
    if (inverseMass <= 0.f)
        return;

    auto twist = std::min(angle / (inverseMass + softness),
                          allowed.along(axis) / inverseMass);
    auto turn = turnAboutAnchor(a, b, anchors, axis * twist);
    a.moveBy(turn.moveA);
    a.turnBy(turn.spinA);
    b.moveBy(turn.moveB);
    b.turnBy(turn.spinB);
}

void drive(
    const Joint& joint, MovingBody& a, MovingBody& b, float seconds, float remaining)
{
    if (joint.drive.stiffness <= 0.f)
        return;

    auto target =
        fromRotationVector(joint.drive.velocity * -remaining) * joint.drive.target;
    auto rotation = atMost(
        rotationBetween(b.placement.orientation, a.placement.orientation * target),
        joint.drive.reach);
    auto softness = 1.f / (joint.drive.stiffness * seconds * seconds);
    auto allowed = Allowance {.done = b.turn - a.turn,
                              .wanted = a.placement.orientation
                                        * joint.drive.velocity * seconds,
                              .furthestAlone = joint.drive.fastest * seconds};
    turnTogether(joint, a, b, rotation, softness, allowed);
}

struct AxisTurn
{
    Vec3 axis;
    float angle = 0.f;
};

// Turns b by both as seen from a, about axes square to each other. They are
// solved at once: a limb turns far more easily about its length than across it,
// so that one twist along their sum would overshoot about one of them, and the
// overshoot come back as speed in every substep.
void turnAboutBoth(const Joint& joint,
                   MovingBody& a,
                   MovingBody& b,
                   const AxisTurn& one,
                   const AxisTurn& other,
                   float softness)
{
    auto anchors = anchorsOf(joint, a, b);
    auto first = turnAboutAnchor(a, b, anchors, one.axis);
    auto second = turnAboutAnchor(a, b, anchors, other.axis);
    auto answerToFirst = first.spinB - first.spinA;
    auto answerToSecond = second.spinB - second.spinA;

    auto firstAnswer = dot(answerToFirst, one.axis) + softness;
    auto secondAnswer = dot(answerToSecond, other.axis) + softness;
    auto shared = dot(answerToFirst, other.axis);
    auto determinant = firstAnswer * secondAnswer - shared * shared;
    if (determinant <= 0.f)
        return;

    auto firstTwist =
        (one.angle * secondAnswer - other.angle * shared) / determinant;
    auto secondTwist =
        (other.angle * firstAnswer - one.angle * shared) / determinant;

    a.moveBy(first.moveA * firstTwist + second.moveA * secondTwist);
    a.turnBy(first.spinA * firstTwist + second.spinA * secondTwist);
    b.moveBy(first.moveB * firstTwist + second.moveB * secondTwist);
    b.turnBy(first.spinB * firstTwist + second.spinB * secondTwist);
}

void turnAcrossHinge(const Joint& joint,
                     MovingBody& a,
                     MovingBody& b,
                     const Vec3& rotation)
{
    if (rotation == Vec3 {})
        return;

    auto toWorld = a.placement.orientation * joint.a.frame.orientation;
    auto axisY = toWorld * Vec3 {0.f, 1.f, 0.f};
    auto axisZ = toWorld * Vec3 {0.f, 0.f, 1.f};
    turnAboutBoth(joint,
                  a,
                  b,
                  {axisY, dot(rotation, axisY)},
                  {axisZ, dot(rotation, axisZ)},
                  0.f);
}

// For a joint that is past the limits of its swing and of its twist.
void limitSwingAndTwist(const Joint& joint,
                        MovingBody& a,
                        MovingBody& b,
                        const SwingTwist& pose,
                        const SwingTwist& allowed,
                        float softness,
                        float slack)
{
    auto now =
        relativeFrame(joint, a.placement.orientation, b.placement.orientation);
    auto swungBack = SwingTwist {.swing = allowed.swing, .twist = pose.twist};
    auto swing =
        worldRotation(joint, a.placement.orientation, now, swungBack.recombined());
    auto swingAngle = length(swing);
    auto twistAngle = wrapAngle(allowed.twist - pose.twist);
    auto total = std::hypot(swingAngle, twistAngle);
    if (total <= slack || swingAngle <= 0.f)
        return;

    auto share = (total - slack) / total;
    auto twistAxis =
        b.placement.orientation * (joint.b.frame.orientation * Vec3 {1.f, 0.f, 0.f});
    turnAboutBoth(joint,
                  a,
                  b,
                  {swing / swingAngle, swingAngle * share},
                  {twistAxis, twistAngle * share},
                  softness);
}

void alignHinge(const Joint& joint, MovingBody& a, MovingBody& b, float slack)
{
    auto now =
        relativeFrame(joint, a.placement.orientation, b.placement.orientation);
    auto pose = separate(now);
    auto aligned = SwingTwist {.swing = {}, .twist = pose.twist}.recombined();
    auto rotation = worldRotation(joint, a.placement.orientation, now, aligned);
    turnAcrossHinge(joint, a, b, allButLast(rotation, slack));
}

void keepInsideLimits(
    const Joint& joint, MovingBody& a, MovingBody& b, float seconds, float slack)
{
    if (std::holds_alternative<HingeLimits>(joint.limits))
        alignHinge(joint, a, b, slack);

    auto now =
        relativeFrame(joint, a.placement.orientation, b.placement.orientation);
    auto pose = separate(now);
    auto allowed = nearestAllowed(pose, joint.limits);

    if (std::holds_alternative<HingeLimits>(joint.limits))
        allowed.swing = pose.swing;

    auto swingsTooFar = allowed.swing != pose.swing;
    auto twistsTooFar = allowed.twist != pose.twist;
    auto softness = joint.limitCompliance / (seconds * seconds);

    if (swingsTooFar && twistsTooFar)
    {
        limitSwingAndTwist(joint, a, b, pose, allowed, softness, slack);
        return;
    }

    if (!swingsTooFar && !twistsTooFar)
        return;

    auto rotation =
        worldRotation(joint, a.placement.orientation, now, allowed.recombined());
    turnTogether(joint, a, b, allButLast(rotation, slack), softness);
}

void slowTurning(MovingBody& a,
                 MovingBody& b,
                 const Offsets& anchors,
                 const Vec3& axis,
                 float impulse)
{
    auto turn = turnAboutAnchor(a, b, anchors, axis * -impulse);
    a.velocity += turn.moveA;
    a.angularVelocity += turn.spinA;
    b.velocity += turn.moveB;
    b.angularVelocity += turn.spinB;
}

struct Turning
{
    Vec3 axis;
    float speed = 0.f;
    float inverseMass = 0.f;
};

Turning turningOf(const MovingBody& a,
                  const MovingBody& b,
                  const Offsets& anchors,
                  const Vec3& spin)
{
    auto speed = length(spin);
    if (speed <= 0.f)
        return {};

    auto axis = spin / speed;
    return {.axis = axis,
            .speed = speed,
            .inverseMass = answerToTwist(a, b, anchors, axis)};
}

// Implicit, so that however strong it is it never overshoots.
void dampSpin(MovingBody& a,
              MovingBody& b,
              const Offsets& anchors,
              const Vec3& excess,
              float damping)
{
    auto [axis, speed, inverseMass] = turningOf(a, b, anchors, excess);
    auto impulse = speed * damping / (1.f + damping * inverseMass);
    if (impulse > 0.f)
        slowTurning(a, b, anchors, axis, impulse);
}

void loseSpin(MovingBody& a,
              MovingBody& b,
              const Offsets& anchors,
              const Vec3& spin,
              float share)
{
    auto [axis, speed, inverseMass] = turningOf(a, b, anchors, spin);
    if (share > 0.f && inverseMass > 0.f)
        slowTurning(a, b, anchors, axis, speed * share / inverseMass);
}

void pullTo(const Guide& guide, MovingBody& body, const Vec3& place, float seconds)
{
    auto apart = atMost(place - body.placement.position, guide.reach);
    auto distance = length(apart);
    if (distance <= 0.f || body.inverseMass <= 0.f)
        return;

    auto direction = apart / distance;
    auto allowed = Allowance {.done = body.shift,
                              .wanted = guide.velocity * seconds,
                              .furthestAlone = guide.fastest * seconds};
    auto softness = 1.f / (guide.stiffness * seconds * seconds);
    auto share = body.inverseMass / (body.inverseMass + softness);
    body.moveBy(direction * std::min(distance * share, allowed.along(direction)));
}

void turnTo(const Guide& guide, MovingBody& body, const Quat& facing, float seconds)
{
    auto rotation =
        atMost(rotationBetween(body.placement.orientation, facing), guide.turnReach);
    auto angle = length(rotation);
    if (angle <= 0.f)
        return;

    auto axis = rotation / angle;
    auto inverseMass = inverseMassAbout(body, axis);
    if (inverseMass <= 0.f)
        return;

    auto allowed = Allowance {.done = body.turn,
                              .wanted = guide.angularVelocity * seconds,
                              .furthestAlone = guide.fastestTurn * seconds};
    auto softness = 1.f / (guide.turnStiffness * seconds * seconds);
    auto twist = std::min(angle / (inverseMass + softness),
                          allowed.along(axis) / inverseMass);
    body.turnBy(body.applyInverseInertia(axis * twist));
}
} // namespace

float AngleRange::nearestTo(float angle) const
{
    if (angle >= lowest && angle <= highest)
        return angle;

    auto below = std::abs(wrapAngle(angle - lowest));
    auto above = std::abs(wrapAngle(angle - highest));
    return below < above ? lowest : highest;
}

void solveJointPosition(const Joint& joint,
                        MovingBody& a,
                        MovingBody& b,
                        float seconds,
                        float remaining,
                        float limitSlack)
{
    drive(joint, a, b, seconds, remaining);
    tightenJoint(joint, a, b, seconds, remaining, limitSlack);
}

void tightenJoint(const Joint& joint,
                  MovingBody& a,
                  MovingBody& b,
                  float seconds,
                  float remaining,
                  float limitSlack)
{
    keepInsideLimits(joint, a, b, seconds, limitSlack);
    holdAnchors(joint, a, b, remaining);
}

void solveJointVelocity(const Joint& joint,
                        MovingBody& a,
                        MovingBody& b,
                        float seconds)
{
    auto spin = b.angularVelocity - a.angularVelocity;
    auto wanted = a.placement.orientation * joint.drive.velocity;
    auto anchors = anchorsOf(joint, a, b);
    dampSpin(a, b, anchors, spin - wanted, joint.drive.damping * seconds);

    auto lost = joint.damping * seconds;
    loseSpin(
        a, b, anchors, b.angularVelocity - a.angularVelocity, lost / (1.f + lost));
}

void solveGuidePosition(const Guide& guide,
                        MovingBody& body,
                        float seconds,
                        float remaining)
{
    if (guide.stiffness > 0.f)
    {
        auto place = guide.target.position - guide.velocity * remaining;
        pullTo(guide, body, place, seconds);
    }

    if (guide.turnStiffness > 0.f)
    {
        auto facing = fromRotationVector(guide.angularVelocity * -remaining)
                      * guide.target.orientation;
        turnTo(guide, body, facing, seconds);
    }
}

void solveGuideVelocity(const Guide& guide,
                        MovingBody& body,
                        MovingBody& fixed,
                        float seconds)
{
    auto damping = guide.damping * seconds;
    auto share = damping * body.inverseMass / (1.f + damping * body.inverseMass);
    body.velocity += (guide.velocity - body.velocity) * share;
    dampSpin(fixed,
             body,
             {},
             body.angularVelocity - guide.angularVelocity,
             guide.turnDamping * seconds);
}

Vec3 jointAnglesOf(const Joint& joint, const Quat& bInA)
{
    auto pose = separate(joint.a.frame.orientation.conjugate() * bInA
                         * joint.b.frame.orientation);
    return {pose.twist, pose.swing.y, pose.swing.z};
}

Quat turnedToAngles(const Joint& joint, const Vec3& angles)
{
    auto pose = SwingTwist {.swing = {0.f, angles.y, angles.z}, .twist = angles.x};
    return normalize(joint.a.frame.orientation * pose.recombined()
                     * joint.b.frame.orientation.conjugate());
}

JointState measureJoint(const Joint& joint, const Placement& a, const Placement& b)
{
    auto apart =
        b.toWorld(joint.b.frame.position) - a.toWorld(joint.a.frame.position);
    auto pose = separate(relativeFrame(joint, a.orientation, b.orientation));
    auto allowed = nearestAllowed(pose, joint.limits);
    auto over = Vec3 {wrapAngle(pose.twist - allowed.twist),
                      pose.swing.y - allowed.swing.y,
                      pose.swing.z - allowed.swing.z};

    return {.separation = length(apart),
            .swingAboutY = pose.swing.y,
            .swingAboutZ = pose.swing.z,
            .twist = pose.twist,
            .overLimit = length(over)};
}
} // namespace EACPModels::Physics
