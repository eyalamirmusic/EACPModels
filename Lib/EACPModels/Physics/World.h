#pragma once

#include "ContactSolver.h"
#include "JointSolver.h"

namespace EACPModels::Physics
{
// Given out in rising order and never used twice.
using JointId = int;
inline constexpr JointId noJoint = -1;

// Bodies that hold each other up fall asleep together, once all of them have
// got nowhere for long enough: trembling on the spot counts as lying still.
struct SleepLimits
{
    bool enabled = true;
    // Metres a second, on average over that time and at the point of the body
    // that moves the most: turning counts by how far it carries the surface.
    float speed = 0.04f;
    float after = 0.5f;
};

struct WorldSettings
{
    Vec3 gravity {0.f, -9.81f, 0.f};
    int substeps = 10;
    // How often a substep goes over the joints and contacts. With fewer, a limp
    // body lying folded up may never come to rest.
    int passes = 3;
    ContactLimits contacts;
    SleepLimits sleep;
};

// Two things that touched in the last step. Either b is a body, or staticShape
// is what World::addStatic returned.
struct Contact
{
    BodyId a = noBody;
    BodyId b = noBody;
    int staticShape = -1;
    // From the moment they met the fastest. The normal points to a.
    Vec3 point;
    Vec3 normal;
    // How fast they closed in, in metres a second.
    float approachSpeed = 0.f;
    // Newton seconds, over the whole step and every point they touch at.
    float impulse = 0.f;
};

// Rigid bodies solved by extended position based dynamics, as in Müller et al.,
// "Detailed Rigid Body Simulation with Extended Position Based Dynamics"
// (2020). The same calls in the same order give the same bits.
class World
{
public:
    World() = default;
    explicit World(const WorldSettings& settingsToUse);

    BodyId addBody(const Body& body);
    // Takes the body's joints with it.
    void removeBody(BodyId id);
    bool hasBody(BodyId id) const;

    // The body must be there. Adding or removing one ends the reference.
    Body& getBody(BodyId id);
    const Body& getBody(BodyId id) const;

    // In the order they were added.
    Span<const BodyId> getBodies() const;

    // Solved in the order they were added: from the trunk outwards holds a body
    // together best.
    JointId addJoint(const Joint& joint);
    void removeJoint(JointId id);
    bool hasJoint(JointId id) const;

    // As getBody: everything about a joint may change between steps.
    Joint& getJoint(JointId id);
    const Joint& getJoint(JointId id) const;
    JointState measureJoint(JointId id) const;

    // Lets a joint that is outside its limits come back gently, as a new one
    // does: call it after moving its bodies or narrowing its limits.
    void easeIntoLimits(JointId id);

    // Each body has one, which pulls at nothing until its stiffness is set.
    Guide& getGuide(BodyId id);
    const Guide& getGuide(BodyId id) const;

    // Returns the index contacts name it by.
    int addStatic(const StaticShape& shape);

    // Ragdoll neighbours, for one.
    void neverCollide(BodyId one, BodyId other);

    // At a point in world space. Nothing moves a kinematic body.
    void applyImpulse(BodyId id, const Vec3& impulse, const Vec3& worldPoint);

    // Gives a kinematic body the velocities that take it to target over the
    // next step of that many seconds.
    void moveKinematic(BodyId id, const Placement& target, float seconds);

    // A sleeping body stays exactly where it is and keeps the contacts it fell
    // asleep with. It wakes with all it rests against when something that moves
    // touches it, when the caller moves, pushes or drives it or a joint of it,
    // and when what it rests on or is joined to moves. Kinematic bodies, and
    // those that a drive or a guide pulls at, never sleep.
    bool isAsleep(BodyId id) const;

    // For a change the world cannot see, such as a new gravity.
    void wake(BodyId id);

    void step(float seconds);

    // What to move the body by for it to stand clear of the static planes if it
    // were at `place`: zero when it does already.
    Vec3 wayOutOfPlanes(BodyId id, const Placement& place) const;

    // In order of a, then b, then static shape.
    Span<const Contact> getContacts() const;

    WorldSettings settings;

private:
    struct IgnoredPair
    {
        BodyId low = noBody;
        BodyId high = noBody;

        auto operator<=>(const IgnoredPair&) const = default;
    };

    struct ActiveContact
    {
        int a = 0;
        int b = 0;
        int staticShape = -1;
        ContactConstraint constraint;
        // On the last corner of a patch, which contact stands for all of it.
        int patchMiddle = -1;
    };

    struct ActiveJoint
    {
        int joint = 0;
        int a = 0;
        int b = 0;
    };

    // What a body's sleep depends on.
    struct Rest
    {
        bool isAsleep() const { return group != noBody; }

        // As the last step left it.
        Placement placement {};
        Vec3 velocity {};
        Vec3 angularVelocity {};
        // Where it has stayed close to since it was last seen to move.
        Placement stillAt {};
        float stillFor = 0.f;
        // The lowest id of those it fell asleep with.
        BodyId group = noBody;
        bool isFree = true;
        bool hasBeenMoved = false;
        bool hasJustFallenAsleep = false;
        // Of a group's root: how long all of the group has been still.
        float groupStillFor = 0.f;
    };

    int indexOf(BodyId id) const;
    int indexOfJoint(JointId id) const;
    int indexOfEnd(const JointEnd& end) const;
    Placement placementOfEnd(const JointEnd& end) const;
    void findJoints();
    bool canCollide(int a, int b) const;

    void startStep();
    void solveSubstep(float seconds, float remaining);
    void applyForces(int index, float seconds);
    void findContacts();
    void findBodyContacts();
    void findStaticContacts();
    void addContacts(int a, int b, int staticShape, const Surface& surface);
    void solvePositions(float seconds, float remaining);
    void solveContactPositions(float seconds);
    void solveVelocities(float seconds);
    void reportContacts();
    void mergeReports();
    void finishStep(float seconds);

    void noteWhatIsFree();
    bool isDisturbing(int index) const;
    bool isAnythingAwake() const;
    int findDisturbedSleeper() const;
    void wakeDisturbed();
    void wakeGroup(BodyId group);
    void wakeThoseRestingOn(BodyId id);
    void wakeEndsOf(const Joint& joint);
    bool wakeTouched(float seconds);
    void measureStillness(float seconds);
    void findRestingGroups();
    void joinGroups(int a, int b);
    int groupRootOf(int index);
    void letRest();

    Vector<BodyId> ids;
    Vector<Body> bodies;
    Vector<Rest> rests;
    Vector<Guide> guides;
    Vector<JointId> jointIds;
    Vector<Joint> joints;
    // How far past its limits each joint may still be, which only shrinks.
    Vector<float> limitSlacks;
    Vector<StaticShape> statics;
    Vector<Bounds> staticBounds;
    Vector<IgnoredPair> ignoredPairs;
    Vector<Contact> contacts;
    // Those of sleeping bodies.
    Vector<Contact> restingContacts;
    BodyId nextId = 0;
    JointId nextJointId = 0;

    // A step's working state: one entry per body, then one that never moves and
    // stands for the static shapes.
    Vector<MovingBody> moving;
    Vector<Bounds> movingBounds;
    Vector<ActiveJoint> activeJoints;
    Vector<ActiveContact> active;
    Vector<Touch> touches;
    // Indices of the bodies woken since they were last looked at.
    Vector<int> woken;
    // Per body, one nearer the root of the group it rests in: a root has itself.
    Vector<int> groupParents;
};
} // namespace EACPModels::Physics
