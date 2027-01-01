#include "World.h"

#include "Rotations.h"

#include <algorithm>
#include <cassert>
#include <tuple>

namespace EACPModels::Physics
{
namespace
{
// Bodies this close are watched, in case another contact pushes them together.
constexpr auto contactMargin = 0.005f;

// How fast joints come back inside their limits, in radians a second.
constexpr auto limitRecoverySpeed = 3.f;
constexpr auto anySlack = 4.f;

Bounds enlarge(const Bounds& bounds, float margin)
{
    auto reach = Vec3 {margin, margin, margin};
    return {.minimum = bounds.minimum - reach, .maximum = bounds.maximum + reach};
}

bool boundsOverlap(const Bounds& a, const Bounds& b)
{
    return a.minimum.x <= b.maximum.x && b.minimum.x <= a.maximum.x
           && a.minimum.y <= b.maximum.y && b.minimum.y <= a.maximum.y
           && a.minimum.z <= b.maximum.z && b.minimum.z <= a.maximum.z;
}

Bounds boundsOfStatic(const Plane&)
{
    return {.minimum = {-Bounds::limit, -Bounds::limit, -Bounds::limit},
            .maximum = {Bounds::limit, Bounds::limit, Bounds::limit}};
}

Bounds boundsOfStatic(const OrientedBox& box)
{
    return box.axisAlignedBounds();
}

float keptAfterDamping(float damping, float seconds)
{
    return 1.f / (1.f + damping * seconds);
}

// Turning changes which axes a body spins about: its angular momentum is what
// stays.
void keepAngularMomentum(MovingBody& body, float seconds)
{
    constexpr auto refinements = 3;
    auto momentum = body.applyInertia(body.angularVelocity);

    for (int i = 0; i < refinements; ++i)
    {
        auto turned = body;
        turned.turnBy(body.angularVelocity * seconds);
        body.angularVelocity = turned.applyInverseInertia(momentum);
    }
}

bool isBox(const Body& body)
{
    return std::holds_alternative<Box>(body.shape);
}

// The middle of a patch, as deep as its corners are on average: no pose that
// frees them all leaves it overlapping. Solved before them it takes the weight
// without a turn, where corners taken one by one rock what rests on them.
Touch middleOf(const Vector<Touch>& patch)
{
    auto middle = Touch {.normal = patch[0].normal};
    auto share = 1.f / static_cast<float>(patch.size());

    for (auto& touch: patch)
    {
        middle.onA += touch.onA * share;
        middle.onB += touch.onB * share;
    }

    return middle;
}

float spreadAround(const Touch& middle, const Vector<Touch>& patch)
{
    auto total = 0.f;
    for (auto& touch: patch)
        total += length(touch.onA - middle.onA);

    return total / static_cast<float>(patch.size());
}

MovingBody holdAt(const Placement& placement)
{
    auto held = MovingBody {};
    held.placement = placement;
    return held;
}

auto contactOrder(const Contact& contact)
{
    return std::tuple {contact.a, contact.b, contact.staticShape};
}
} // namespace

World::World(const WorldSettings& settingsToUse)
    : settings(settingsToUse)
{
}

BodyId World::addBody(const Body& body)
{
    ids.add(nextId);
    bodies.add(body);
    guides.add(Guide {});
    rests.add(Rest {.placement = body.placement, .stillAt = body.placement});
    return nextId++;
}

void World::removeBody(BodyId id)
{
    if (!hasBody(id))
        return;

    wake(id);
    wakeThoseRestingOn(id);

    auto index = indexOf(id);
    ids.erase(ids.begin() + index);
    bodies.erase(bodies.begin() + index);
    guides.erase(guides.begin() + index);
    rests.erase(rests.begin() + index);

    for (int i = joints.size() - 1; i >= 0; --i)
    {
        if (joints[i].a.body == id || joints[i].b.body == id)
            removeJoint(jointIds[i]);
    }

    std::erase_if(ignoredPairs.getVector(),
                  [id](const IgnoredPair& pair)
                  { return pair.low == id || pair.high == id; });
}

int World::indexOf(BodyId id) const
{
    auto found = std::lower_bound(ids.begin(), ids.end(), id);
    return static_cast<int>(found - ids.begin());
}

bool World::hasBody(BodyId id) const
{
    return std::binary_search(ids.begin(), ids.end(), id);
}

Body& World::getBody(BodyId id)
{
    assert(hasBody(id));
    return bodies[indexOf(id)];
}

const Body& World::getBody(BodyId id) const
{
    assert(hasBody(id));
    return bodies[indexOf(id)];
}

Span<const BodyId> World::getBodies() const
{
    return {ids.getVector().data(), ids.getSize()};
}

JointId World::addJoint(const Joint& joint)
{
    jointIds.add(nextJointId);
    joints.add(joint);
    limitSlacks.add(anySlack);
    wakeEndsOf(joint);
    return nextJointId++;
}

void World::removeJoint(JointId id)
{
    if (!hasJoint(id))
        return;

    auto index = indexOfJoint(id);
    wakeEndsOf(joints[index]);
    jointIds.erase(jointIds.begin() + index);
    joints.erase(joints.begin() + index);
    limitSlacks.erase(limitSlacks.begin() + index);
}

void World::easeIntoLimits(JointId id)
{
    assert(hasJoint(id));
    auto index = indexOfJoint(id);
    limitSlacks[index] = anySlack;
    wakeEndsOf(joints[index]);
}

int World::indexOfJoint(JointId id) const
{
    auto found = std::lower_bound(jointIds.begin(), jointIds.end(), id);
    return static_cast<int>(found - jointIds.begin());
}

bool World::hasJoint(JointId id) const
{
    return std::binary_search(jointIds.begin(), jointIds.end(), id);
}

Joint& World::getJoint(JointId id)
{
    assert(hasJoint(id));
    return joints[indexOfJoint(id)];
}

const Joint& World::getJoint(JointId id) const
{
    assert(hasJoint(id));
    return joints[indexOfJoint(id)];
}

Placement World::placementOfEnd(const JointEnd& end) const
{
    return end.body == noBody ? Placement {} : getBody(end.body).placement;
}

JointState World::measureJoint(JointId id) const
{
    auto& joint = getJoint(id);
    return Physics::measureJoint(
        joint, placementOfEnd(joint.a), placementOfEnd(joint.b));
}

Guide& World::getGuide(BodyId id)
{
    assert(hasBody(id));
    return guides[indexOf(id)];
}

const Guide& World::getGuide(BodyId id) const
{
    assert(hasBody(id));
    return guides[indexOf(id)];
}

int World::addStatic(const StaticShape& shape)
{
    statics.add(shape);
    staticBounds.add(std::visit(
        [](const auto& solid) { return boundsOfStatic(solid); }, shape.shape));
    return statics.size() - 1;
}

Vec3 World::wayOutOfPlanes(BodyId id, const Placement& place) const
{
    auto& shape = getBody(id).shape;
    auto wayOut = Vec3 {};

    for (auto& fixed: statics)
    {
        auto plane = std::get_if<Plane>(&fixed.shape);
        if (plane == nullptr)
            continue;

        auto height = dot(place.position + wayOut - plane->point, plane->normal);
        auto reach = reachAlong(shape, place.orientation, plane->normal);
        wayOut += plane->normal * std::max(reach - height, 0.f);
    }

    return wayOut;
}

void World::neverCollide(BodyId one, BodyId other)
{
    auto pair = IgnoredPair {std::min(one, other), std::max(one, other)};
    auto place = std::lower_bound(ignoredPairs.begin(), ignoredPairs.end(), pair);

    if (place == ignoredPairs.end() || *place != pair)
        ignoredPairs.insert(static_cast<int>(place - ignoredPairs.begin()), pair);
}

void World::applyImpulse(BodyId id, const Vec3& impulse, const Vec3& worldPoint)
{
    wake(id);

    auto& body = getBody(id);
    auto struck = startMoving(body);
    auto nothing = MovingBody {};
    applyImpulses(
        struck, nothing, {worldPoint - body.placement.position, {}}, impulse);

    body.velocity = struck.velocity;
    body.angularVelocity = struck.angularVelocity;
}

void World::moveKinematic(BodyId id, const Placement& target, float seconds)
{
    if (seconds <= 0.f)
        return;

    auto& body = getBody(id);
    body.velocity = (target.position - body.placement.position) / seconds;
    body.angularVelocity =
        rotationBetween(body.placement.orientation, target.orientation) / seconds;
}

Span<const Contact> World::getContacts() const
{
    return {contacts.getVector().data(), contacts.getSize()};
}

void World::step(float seconds)
{
    if (seconds <= 0.f)
        return;

    auto substeps = std::max(settings.substeps, 1);
    auto substep = seconds / static_cast<float>(substeps);

    startStep();

    if (isAnythingAwake())
        for (int i = 0; i < substeps; ++i)
            solveSubstep(substep, substep * static_cast<float>(substeps - 1 - i));

    for (auto& contact: restingContacts)
        contacts.add(contact);

    mergeReports();
    finishStep(seconds);
}

void World::startStep()
{
    wakeDisturbed();
    contacts.clear();
    moving.clear();

    for (int i = 0; i < bodies.size(); ++i)
        moving.add(rests[i].isAsleep() ? holdAt(bodies[i].placement)
                                       : startMoving(bodies[i]));

    moving.add(MovingBody {});
    findJoints();
}

void World::solveSubstep(float seconds, float remaining)
{
    for (int i = 0; i < bodies.size(); ++i)
        applyForces(i, seconds);

    for (auto& body: moving)
        predictMovement(body, seconds);

    findContacts();
    while (wakeTouched(seconds))
        findContacts();

    solvePositions(seconds, remaining);

    for (auto& body: moving)
        deriveVelocities(body, seconds);

    solveVelocities(seconds);
    reportContacts();
}

int World::indexOfEnd(const JointEnd& end) const
{
    return end.body == noBody ? bodies.size() : indexOf(end.body);
}

void World::findJoints()
{
    activeJoints.clear();

    for (int i = 0; i < joints.size(); ++i)
    {
        auto a = indexOfEnd(joints[i].a);
        auto b = indexOfEnd(joints[i].b);
        auto canMove = moving[a].inverseMass > 0.f || moving[b].inverseMass > 0.f;

        if (!canMove)
        {
            auto sleeps = isAsleep(joints[i].a.body) || isAsleep(joints[i].b.body);
            if (!sleeps)
                limitSlacks[i] = anySlack;
            continue;
        }

        auto state = Physics::measureJoint(
            joints[i], moving[a].placement, moving[b].placement);
        limitSlacks[i] = std::min(limitSlacks[i], state.overLimit);
        activeJoints.add({i, a, b});
    }
}

void World::applyForces(int index, float seconds)
{
    auto& body = bodies[index];
    if (body.kinematic || rests[index].isAsleep())
        return;

    auto& mover = moving[index];
    mover.velocity += settings.gravity * seconds;
    mover.velocity *= keptAfterDamping(body.linearDamping, seconds);
    keepAngularMomentum(mover, seconds);
    mover.angularVelocity *= keptAfterDamping(body.angularDamping, seconds);
}

bool World::canCollide(int a, int b) const
{
    if (bodies[a].kinematic && bodies[b].kinematic)
        return false;

    if (!bodies[a].filter.allows(bodies[b].filter))
        return false;

    return !std::binary_search(
        ignoredPairs.begin(), ignoredPairs.end(), IgnoredPair {ids[a], ids[b]});
}

void World::findContacts()
{
    active.clear();
    movingBounds.clear();

    for (int i = 0; i < bodies.size(); ++i)
        movingBounds.add(
            enlarge(boundsOf(bodies[i].shape, moving[i].placement), contactMargin));

    findBodyContacts();
    findStaticContacts();
}

void World::findBodyContacts()
{
    for (int a = 0; a < bodies.size(); ++a)
    {
        auto eitherMayMove = isDisturbing(a);

        for (int b = a + 1; b < bodies.size(); ++b)
        {
            if (!boundsOverlap(movingBounds[a], movingBounds[b])
                || !(eitherMayMove || isDisturbing(b)) || !canCollide(a, b))
                continue;

            touches.clear();
            findTouches(bodies[a].shape,
                        moving[a].placement,
                        bodies[b].shape,
                        moving[b].placement,
                        contactMargin,
                        touches);
            addContacts(
                a, b, -1, combineSurfaces(bodies[a].surface, bodies[b].surface));
        }
    }
}

void World::findStaticContacts()
{
    for (int a = 0; a < bodies.size(); ++a)
    {
        auto& body = bodies[a];
        if (body.kinematic || rests[a].isAsleep())
            continue;

        for (int s = 0; s < statics.size(); ++s)
        {
            auto& fixed = statics[s];
            if (!boundsOverlap(movingBounds[a], staticBounds[s])
                || !body.filter.allows(fixed.filter))
                continue;

            auto touch = [&](const auto& solid)
            {
                findTouches(
                    body.shape, moving[a].placement, solid, contactMargin, touches);
            };
            touches.clear();
            std::visit(touch, fixed.shape);
            addContacts(
                a, bodies.size(), s, combineSurfaces(body.surface, fixed.surface));
        }
    }
}

void World::addContacts(int a, int b, int staticShape, const Surface& surface)
{
    auto addContact = [&](const Touch& touch, float gripRadius = 0.f)
    {
        auto contact = makeContact(touch, surface, moving[a], moving[b]);
        contact.gripRadius = gripRadius;
        active.add({a, b, staticShape, contact});
    };
    auto isPatch = touches.size() > 1
                   && (isBox(bodies[a]) || (staticShape < 0 && isBox(bodies[b])));

    auto patchMiddle = -1;

    if (isPatch)
    {
        auto middle = middleOf(touches);
        addContact(middle, spreadAround(middle, touches));

        if (active.back().constraint.standsForPatch())
            patchMiddle = active.size() - 1;
    }

    for (auto& touch: touches)
        addContact(touch);

    if (patchMiddle >= 0)
        active.back().patchMiddle = patchMiddle;
}

void World::solvePositions(float seconds, float remaining)
{
    for (int i = 0; i < guides.size(); ++i)
        solveGuidePosition(guides[i], moving[i], seconds, remaining);

    for (auto& [joint, a, b]: activeJoints)
    {
        auto& slack = limitSlacks[joint];
        slack = std::max(slack - limitRecoverySpeed * seconds, 0.f);
        solveJointPosition(
            joints[joint], moving[a], moving[b], seconds, remaining, slack);
    }

    solveContactPositions(seconds);

    for (int pass = 1; pass < settings.passes; ++pass)
    {
        for (auto& [joint, a, b]: activeJoints)
            tightenJoint(joints[joint],
                         moving[a],
                         moving[b],
                         seconds,
                         remaining,
                         limitSlacks[joint]);

        solveContactPositions(seconds);
    }
}

void World::solveContactPositions(float seconds)
{
    for (auto& [a, b, staticShape, constraint, patchMiddle]: active)
    {
        solveContactPosition(
            constraint, moving[a], moving[b], seconds, settings.contacts);

        if (patchMiddle >= 0)
            holdPatch(active[patchMiddle].constraint, moving[a], moving[b], seconds);
    }
}

void World::solveVelocities(float seconds)
{
    for (int i = 0; i < guides.size(); ++i)
        solveGuideVelocity(guides[i], moving[i], moving[bodies.size()], seconds);

    for (auto& [joint, a, b]: activeJoints)
        solveJointVelocity(joints[joint], moving[a], moving[b], seconds);

    for (auto& [a, b, staticShape, constraint, patchMiddle]: active)
        solveContactVelocity(
            constraint, moving[a], moving[b], seconds, settings.contacts);
}

void World::reportContacts()
{
    for (auto& [a, b, staticShape, constraint, patchMiddle]: active)
    {
        if (constraint.pushMultiplier <= 0.f)
            continue;

        contacts.add({.a = ids[a],
                      .b = staticShape < 0 ? ids[b] : noBody,
                      .staticShape = staticShape,
                      .point = moving[a].placement.toWorld(constraint.localA),
                      .normal = constraint.normal,
                      .approachSpeed = std::max(constraint.approachSpeed, 0.f),
                      .impulse = constraint.impulse});
    }
}

void World::mergeReports()
{
    std::stable_sort(contacts.begin(),
                     contacts.end(),
                     [](const Contact& a, const Contact& b)
                     { return contactOrder(a) < contactOrder(b); });

    auto merged = 0;
    for (int i = 0; i < contacts.size(); ++i)
    {
        auto next = contacts[i];
        auto isNew =
            merged == 0 || contactOrder(contacts[merged - 1]) != contactOrder(next);

        if (isNew)
        {
            contacts[merged++] = next;
            continue;
        }

        auto& known = contacts[merged - 1];
        next.impulse += known.impulse;

        if (next.approachSpeed > known.approachSpeed)
            known = next;
        else
            known.impulse = next.impulse;
    }
    contacts.resize(merged);
}

void World::finishStep(float seconds)
{
    for (int i = 0; i < bodies.size(); ++i)
    {
        auto& body = bodies[i];
        body.placement = moving[i].placement;

        if (!body.kinematic)
        {
            body.velocity = moving[i].velocity;
            body.angularVelocity = moving[i].angularVelocity;
        }
    }

    measureStillness(seconds);

    if (settings.sleep.enabled)
        letRest();
}
} // namespace EACPModels::Physics
