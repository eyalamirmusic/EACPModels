#include "HumanoidBones.h"

#include <algorithm>
#include <string>

namespace EACPModels
{
namespace
{
enum class BonePart
{
    None,
    Pelvis,
    Spine,
    Neck,
    Head,
    // The clavicle if an upper arm hangs from it, else the upper arm.
    Shoulder,
    Clavicle,
    UpperArm,
    LowerArm,
    Hand,
    // The thigh, unless one hangs from it.
    Hip,
    Thigh,
    Calf,
    Foot,
    Ball
};

enum class BoneSide
{
    Middle,
    Left,
    Right
};

// Bones of one body have all the same prefix.
enum class BonePrefix
{
    None,
    Mixamo,
    Rigify,
    Vrm
};

struct BoneWord
{
    std::string_view text;
    BonePart part = BonePart::None;
};

constexpr BoneWord middleBoneWords[] = {{"hips", BonePart::Pelvis},
                                        {"hip", BonePart::Pelvis},
                                        {"pelvis", BonePart::Pelvis},
                                        {"spine", BonePart::Spine},
                                        {"chest", BonePart::Spine},
                                        {"upperchest", BonePart::Spine},
                                        {"lowerback", BonePart::Spine},
                                        {"waist", BonePart::Spine},
                                        {"abdomen", BonePart::Spine},
                                        {"neck", BonePart::Neck},
                                        {"head", BonePart::Head}};

constexpr BoneWord sidedBoneWords[] = {
    {"shoulder", BonePart::Shoulder}, {"clavicle", BonePart::Clavicle},
    {"collar", BonePart::Clavicle},   {"arm", BonePart::UpperArm},
    {"upperarm", BonePart::UpperArm}, {"forearm", BonePart::LowerArm},
    {"lowerarm", BonePart::LowerArm}, {"elbow", BonePart::LowerArm},
    {"hand", BonePart::Hand},         {"wrist", BonePart::Hand},
    {"hip", BonePart::Hip},           {"thigh", BonePart::Thigh},
    {"upleg", BonePart::Thigh},       {"upperleg", BonePart::Thigh},
    {"calf", BonePart::Calf},         {"shin", BonePart::Calf},
    {"leg", BonePart::Calf},          {"lowerleg", BonePart::Calf},
    {"knee", BonePart::Calf},         {"foot", BonePart::Foot},
    {"ankle", BonePart::Foot},        {"ball", BonePart::Ball},
    {"toe", BonePart::Ball},          {"toes", BonePart::Ball},
    {"toebase", BonePart::Ball}};

struct BoneLabel
{
    bool isBone() const { return part != BonePart::None; }

    bool isSameBoneAs(const BoneLabel& other) const
    {
        return part == other.part && side == other.side;
    }

    BonePart part = BonePart::None;
    BoneSide side = BoneSide::Middle;
    BonePrefix prefix = BonePrefix::None;
    bool isNumbered = false;
    std::string_view word;
};

bool isUpperLetter(char c)
{
    return c >= 'A' && c <= 'Z';
}

bool isLowerLetter(char c)
{
    return c >= 'a' && c <= 'z';
}

bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

char lowerLetter(char c)
{
    return isUpperLetter(c) ? static_cast<char>(c - 'A' + 'a') : c;
}

bool takePrefix(std::string_view& name, std::string_view lowerPrefix)
{
    if (name.size() < lowerPrefix.size()
        || !std::equal(lowerPrefix.begin(),
                       lowerPrefix.end(),
                       name.begin(),
                       [](char wanted, char c) { return wanted == lowerLetter(c); }))
        return false;

    name.remove_prefix(lowerPrefix.size());
    return true;
}

BonePrefix takeBonePrefix(std::string_view& name)
{
    auto isMixamo = takePrefix(name, "mixamorig");

    if (isMixamo)
    {
        while (!name.empty() && isDigit(name.front()))
            name.remove_prefix(1);
    }

    if (auto separator = name.find_last_of(":|"); separator != name.npos)
        name.remove_prefix(separator + 1);

    if (isMixamo || takePrefix(name, "mixamorig"))
        return BonePrefix::Mixamo;

    if (takePrefix(name, "def-") || takePrefix(name, "def_"))
        return BonePrefix::Rigify;

    if (takePrefix(name, "j_bip_"))
    {
        takePrefix(name, "c_");
        return BonePrefix::Vrm;
    }

    return BonePrefix::None;
}

// "LeftUpLeg" and "left_up.leg" are left, up and leg; numbers are left out.
Vector<std::string> lowerCaseWords(std::string_view name)
{
    auto words = Vector<std::string> {};
    auto startsWord = true;

    for (std::size_t i = 0; i < name.size(); ++i)
    {
        auto c = name[i];

        if (!isUpperLetter(c) && !isLowerLetter(c))
        {
            startsWord = true;
            continue;
        }

        if (i > 0 && isUpperLetter(c))
        {
            auto endsCapitals = isUpperLetter(name[i - 1]) && i + 1 < name.size()
                                && isLowerLetter(name[i + 1]);
            startsWord = startsWord || isLowerLetter(name[i - 1]) || endsCapitals;
        }

        if (startsWord)
            words.add(std::string {});

        words.back() += lowerLetter(c);
        startsWord = false;
    }

    return words;
}

BoneSide sideNamed(std::string_view word)
{
    if (word == "l" || word == "left")
        return BoneSide::Left;

    if (word == "r" || word == "right")
        return BoneSide::Right;

    return BoneSide::Middle;
}

BoneSide takeSide(Vector<std::string>& words)
{
    if (words.size() < 2)
        return BoneSide::Middle;

    for (auto index: {0, words.size() - 1})
    {
        if (auto side = sideNamed(words[index]); side != BoneSide::Middle)
        {
            words.removeAt(index);
            return side;
        }
    }

    return BoneSide::Middle;
}

BoneSide takeSide(std::string& joined)
{
    for (auto side: {BoneSide::Left, BoneSide::Right})
    {
        auto word = std::string_view {side == BoneSide::Left ? "left" : "right"};

        if (joined.starts_with(word))
        {
            joined.erase(0, word.size());
            return side;
        }

        if (joined.ends_with(word))
        {
            joined.resize(joined.size() - word.size());
            return side;
        }
    }

    return BoneSide::Middle;
}

BoneLabel boneLabelOf(std::string_view name)
{
    auto label = BoneLabel {};
    label.prefix = takeBonePrefix(name);
    label.isNumbered = std::any_of(name.begin(), name.end(), isDigit);

    auto words = lowerCaseWords(name);
    label.side = takeSide(words);

    auto joined = std::string {};
    for (const auto& word: words)
        joined += word;

    if (label.side == BoneSide::Middle)
        label.side = takeSide(joined);

    auto known = label.side == BoneSide::Middle
                     ? Span<const BoneWord> {middleBoneWords}
                     : Span<const BoneWord> {sidedBoneWords};

    for (const auto& word: known)
    {
        if (word.text == joined)
        {
            label.part = word.part;
            label.word = word.text;
        }
    }

    return label;
}

bool isTrunkPart(BonePart part)
{
    return part == BonePart::Pelvis || part == BonePart::Spine
           || part == BonePart::Neck;
}

BodyJoint onSide(BodyJoint left, BoneSide side)
{
    return side == BoneSide::Right ? mirrored(left) : left;
}

int countOf(const HumanoidBones& bones)
{
    return bodyJointCount - bones.missing().size();
}

bool hasWholeLimb(const HumanoidBones& bones)
{
    for (auto end: {BodyJoint::LeftHand,
                    BodyJoint::RightHand,
                    BodyJoint::LeftFoot,
                    BodyJoint::RightFoot})
    {
        auto middle = *parentOf(end);

        if (bones.has(end) && bones.has(middle) && bones.has(*parentOf(middle)))
            return true;
    }

    return false;
}

// A body found by the words in its names and by what hangs from what.
class BoneSearch
{
public:
    BoneSearch(const Model& modelToSearch, int firstNodeToUse)
        : model(modelToSearch)
        , firstNode(firstNodeToUse)
    {
        labels.resize(model.nodes.size());

        for (int i = firstNode; i < model.nodes.size(); ++i)
        {
            labels[i] = boneLabelOf(model.nodes[i].name);

            if (labels[i].isBone())
                named.add(i);
        }

        if (named.empty())
            return;

        findSkinned();
        settleShouldersAndHips();
        settleSpinesThatCarryLegs();
    }

    HumanoidBones firstBody() const
    {
        for (auto node: named)
        {
            if (labels[node].part != BonePart::Pelvis || topOf(node) != node)
                continue;

            auto body = bodyFrom(node);

            if (hasWholeLimb(body))
                return body;
        }

        return {};
    }

private:
    void findSkinned()
    {
        isSkinned.resize(model.nodes.size());

        for (const auto& skin: model.skins)
        {
            for (auto joint: skin.joints)
            {
                if (joint >= 0 && joint < isSkinned.size())
                    isSkinned[joint] = 1;
            }
        }
    }

    // The bone a node hangs from, past nodes that are none of this body's.
    int boneAbove(int node) const
    {
        auto prefix = labels[node].prefix;

        for (auto at = model.nodes[node].parent; at >= 0;
             at = model.nodes[at].parent)
        {
            if (labels[at].isBone() && labels[at].prefix == prefix)
                return at;
        }

        return -1;
    }

    // The first segment of a bone that is split into several.
    int topOf(int node) const
    {
        for (auto above = boneAbove(node);
             above >= 0 && labels[above].isSameBoneAs(labels[node]);
             above = boneAbove(above))
            node = above;

        return node;
    }

    void settleShouldersAndHips()
    {
        auto carriesLimb = Vector<char> {};
        carriesLimb.resize(model.nodes.size());

        for (auto node: named)
        {
            auto above = boneAbove(node);

            if (above < 0 || labels[above].side != labels[node].side)
                continue;

            auto part = labels[node].part;
            auto abovePart = labels[above].part;

            if ((part == BonePart::UpperArm && abovePart == BonePart::Shoulder)
                || (part == BonePart::Thigh && abovePart == BonePart::Hip))
                carriesLimb[topOf(above)] = 1;
        }

        auto settled = labels;

        for (auto node: named)
        {
            auto carries = carriesLimb[topOf(node)] != 0;
            auto& part = settled[node].part;

            if (part == BonePart::Shoulder)
                part = carries ? BonePart::Clavicle : BonePart::UpperArm;
            else if (part == BonePart::Hip)
                part = carries ? BonePart::None : BonePart::Thigh;
        }

        labels = settled;
    }

    // Rigify's pelvis is the first bone of its spine.
    void settleSpinesThatCarryLegs()
    {
        for (auto node: named)
        {
            if (labels[node].part != BonePart::Thigh)
                continue;

            auto above = boneAbove(node);

            if (above >= 0 && labels[above].part == BonePart::Spine
                && boneAbove(above) < 0)
                labels[above].part = BonePart::Pelvis;
        }
    }

    // From the pelvis, which is left out, to the node. Empty if the node hangs
    // from anything but the trunk.
    Vector<int> trunkTo(int node, int pelvis) const
    {
        auto path = Vector<int> {node};

        for (auto at = boneAbove(node); at >= 0; at = boneAbove(at))
        {
            if (topOf(at) == pelvis)
            {
                std::reverse(path.begin(), path.end());
                return path;
            }

            auto isSegment = labels[at].isSameBoneAs(labels[node]);

            if (!isSegment && !isTrunkPart(labels[at].part))
                break;

            path.add(at);
        }

        return {};
    }

    bool isPreferred(int node, int toOther) const
    {
        if (isSkinned[node] != isSkinned[toOther])
            return isSkinned[node] != 0;

        return !labels[node].isNumbered && labels[toOther].isNumbered;
    }

    template <typename Hangs>
    int findBone(BonePart part, BoneSide side, const Hangs& hangsRight) const
    {
        auto best = -1;

        for (auto node: named)
        {
            if (labels[node].part == part && labels[node].side == side
                && topOf(node) == node && hangsRight(node)
                && (best < 0 || isPreferred(node, best)))
                best = node;
        }

        return best;
    }

    Vector<int> findTrunk(int pelvis) const
    {
        auto hangs = [&](int node) { return !trunkTo(node, pelvis).empty(); };

        for (auto part: {BonePart::Head, BonePart::Neck})
        {
            if (auto tip = findBone(part, BoneSide::Middle, hangs); tip >= 0)
                return trunkTo(tip, pelvis);
        }

        auto longest = Vector<int> {};

        for (auto node: named)
        {
            if (labels[node].part != BonePart::Spine)
                continue;

            if (auto path = trunkTo(node, pelvis); path.size() > longest.size())
                longest = path;
        }

        return longest;
    }

    void addArm(HumanoidBones& body, int pelvis, BoneSide side) const
    {
        auto hangsFromTrunk = [&](int node)
        {
            auto above = boneAbove(node);
            return above >= 0 && isTrunkPart(labels[above].part)
                   && (topOf(above) == pelvis || !trunkTo(above, pelvis).empty());
        };

        auto clavicle = findBone(BonePart::Clavicle, side, hangsFromTrunk);
        auto upper = clavicle < 0 ? -1 : boneBelow(clavicle, BonePart::UpperArm);

        if (upper < 0)
            upper = findBone(BonePart::UpperArm, side, hangsFromTrunk);

        auto lower = boneBelow(upper, BonePart::LowerArm);
        body.set(onSide(BodyJoint::LeftClavicle, side), clavicle);
        body.set(onSide(BodyJoint::LeftUpperArm, side), upper);
        body.set(onSide(BodyJoint::LeftLowerArm, side), lower);
        body.set(onSide(BodyJoint::LeftHand, side),
                 boneBelow(lower, BonePart::Hand));
    }

    void addLeg(HumanoidBones& body, int pelvis, BoneSide side) const
    {
        auto thigh = boneBelow(pelvis, BonePart::Thigh, side);
        auto calf = boneBelow(thigh, BonePart::Calf);
        auto foot = boneBelow(calf, BonePart::Foot);
        body.set(onSide(BodyJoint::LeftThigh, side), thigh);
        body.set(onSide(BodyJoint::LeftCalf, side), calf);
        body.set(onSide(BodyJoint::LeftFoot, side), foot);
        body.set(onSide(BodyJoint::LeftBall, side), boneBelow(foot, BonePart::Ball));
    }

    int boneBelow(int parent, BonePart part) const
    {
        return parent < 0 ? -1 : boneBelow(parent, part, labels[parent].side);
    }

    int boneBelow(int parent, BonePart part, BoneSide side) const
    {
        auto hangs = [&](int node)
        {
            auto above = boneAbove(node);
            return above >= 0 && topOf(above) == parent;
        };

        return findBone(part, side, hangs);
    }

    void addTrunk(HumanoidBones& body, const Vector<int>& trunk) const
    {
        auto spine = Vector<int> {};

        for (auto node: trunk)
        {
            auto part = labels[node].part;

            if (part == BonePart::Spine)
                spine.add(node);
            else if (part == BonePart::Neck && !body.has(BodyJoint::Neck))
                body.set(BodyJoint::Neck, node);
            else if (part == BonePart::Head)
                body.set(BodyJoint::Head, node);
        }

        if (spine.size() == trunk.size())
            splitNeckFrom(spine, body);

        if (spine.empty())
            return;

        body.set(BodyJoint::UpperSpine, spine.back());

        if (spine.size() > 1)
            body.set(BodyJoint::LowerSpine, spine[0]);

        if (spine.size() > 2)
            body.set(BodyJoint::MiddleSpine, spine[spine.size() / 2]);
    }

    // Rigify's neck and head are the spine bones above the one with the arms.
    void splitNeckFrom(Vector<int>& spine, HumanoidBones& body) const
    {
        auto chest = -1;

        for (auto joint: {BodyJoint::LeftClavicle,
                          BodyJoint::RightClavicle,
                          BodyJoint::LeftUpperArm,
                          BodyJoint::RightUpperArm})
        {
            if (chest < 0 && body.has(joint))
                chest = boneAbove(body.nodeOf(joint));
        }

        auto found = std::find(spine.begin(), spine.end(), chest);

        if (found == spine.end())
            return;

        auto count = static_cast<int>(found - spine.begin()) + 1;

        if (spine.size() > count)
            body.set(BodyJoint::Head, spine.back());

        if (spine.size() > count + 1)
            body.set(BodyJoint::Neck, spine[count]);

        spine.resize(count);
    }

    HumanoidBones bodyFrom(int pelvis) const
    {
        auto body = HumanoidBones {};
        body.set(BodyJoint::Pelvis, pelvis);

        for (auto side: {BoneSide::Left, BoneSide::Right})
        {
            addArm(body, pelvis, side);
            addLeg(body, pelvis, side);
        }

        addTrunk(body, findTrunk(pelvis));
        body.naming = namingOf(body);
        return body;
    }

    BoneNaming namingOf(const HumanoidBones& body) const
    {
        switch (labels[body.nodeOf(BodyJoint::Pelvis)].prefix)
        {
            case BonePrefix::Mixamo:
                return BoneNaming::Mixamo;
            case BonePrefix::Rigify:
                return BoneNaming::Rigify;
            case BonePrefix::Vrm:
                return BoneNaming::Humanoid;
            case BonePrefix::None:
                break;
        }

        auto wordOf = [&](BodyJoint left)
        {
            auto joint = body.has(left) ? left : mirrored(left);
            return body.has(joint) ? labels[body.nodeOf(joint)].word
                                   : std::string_view {};
        };

        auto upper = wordOf(BodyJoint::LeftThigh);
        auto lower = wordOf(BodyJoint::LeftCalf);

        if (upper == "thigh" && lower == "calf")
            return BoneNaming::Unreal;

        if (upper == "thigh" && lower == "shin")
            return BoneNaming::Rigify;

        if (upper == "upperleg" && lower == "lowerleg")
            return BoneNaming::Humanoid;

        if ((upper == "upleg" && lower == "leg")
            || (upper == "hip" && lower == "knee"))
            return BoneNaming::MotionCapture;

        return BoneNaming::Other;
    }

    const Model& model;
    int firstNode = 0;
    Vector<BoneLabel> labels;
    Vector<char> isSkinned;
    // The nodes whose names have a bone's word, in order.
    Vector<int> named;
};

HumanoidBones bonesNamedExactly(const Model& model, int firstNode)
{
    auto bones = HumanoidBones {};

    for (int i = firstNode; i < model.nodes.size(); ++i)
    {
        for (auto joint: bodyJoints())
        {
            if (!bones.has(joint) && model.nodes[i].name == nodeNameOf(joint))
            {
                bones.set(joint, i);
                bones.naming = BoneNaming::Unreal;
            }
        }
    }

    return bones;
}

int lowestNodeOf(const HumanoidBones& bones)
{
    auto lowest = -1;

    for (auto node: bones.nodes)
    {
        if (node >= 0 && (lowest < 0 || node < lowest))
            lowest = node;
    }

    return lowest;
}

bool hangsTogether(const Model& model, const HumanoidBones& bones)
{
    auto pelvis = bones.nodeOf(BodyJoint::Pelvis);

    return std::all_of(bones.nodes.begin(),
                       bones.nodes.end(),
                       [&](int node)
                       {
                           auto at = node;

                           while (at >= 0 && at != pelvis)
                               at = model.nodes[at].parent;

                           return node < 0 || at == pelvis;
                       });
}

// Spares the search where no other body can come first.
bool isSurelyFirst(const Model& model, const HumanoidBones& bones, int firstNode)
{
    if (!bones.canBePosed() || !hangsTogether(model, bones))
        return false;

    auto lowest = lowestNodeOf(bones);

    for (int i = firstNode; i < lowest; ++i)
    {
        if (boneLabelOf(model.nodes[i].name).isBone())
            return false;
    }

    return true;
}

bool isBetterThanExact(const HumanoidBones& body, const HumanoidBones& exact)
{
    if (body.naming == BoneNaming::None)
        return false;

    if (exact.naming == BoneNaming::None)
        return true;

    auto shared = 0;

    for (auto joint: bodyJoints())
    {
        if (body.has(joint) && body.nodeOf(joint) == exact.nodeOf(joint))
            ++shared;
    }

    auto isMostlyExact = shared * 2 >= countOf(body);
    return !isMostlyExact && lowestNodeOf(body) <= lowestNodeOf(exact);
}

bool isNameOfFinger(HandFinger finger, std::string_view word)
{
    switch (finger)
    {
        case HandFinger::Index:
            return word == "index";
        case HandFinger::Middle:
            return word == "middle";
        case HandFinger::Ring:
            return word == "ring";
        default:
            return word == "pinky" || word == "little";
    }
}

// The bones inside the palm have other words as well, as "metacarpal", and so do
// props in the hand.
bool isFingerNamed(std::string_view name, HandFinger finger)
{
    takeBonePrefix(name);
    auto words = lowerCaseWords(name);
    takeSide(words);

    auto joined = std::string {};
    for (const auto& word: words)
        joined += word;

    takeSide(joined);
    auto rest = std::string_view {joined};

    for (auto before: {"hand", "finger"})
        takePrefix(rest, before);

    // Rigify's "f_middle".
    if (rest.starts_with("f") && isNameOfFinger(finger, rest.substr(1)))
        return true;

    for (std::string_view after: {"proximal", "finger"})
    {
        if (rest.ends_with(after))
            rest.remove_suffix(after.size());
    }

    return isNameOfFinger(finger, rest);
}
} // namespace

int findFingerRoot(const Model& model, int handNode, HandFinger finger)
{
    if (handNode < 0 || handNode >= model.nodes.size())
        return -1;

    auto level = model.nodes[handNode].children;

    while (!level.empty())
    {
        auto next = Vector<int> {};

        for (auto node: level)
        {
            if (isFingerNamed(model.nodes[node].name, finger))
                return node;

            for (auto child: model.nodes[node].children)
                next.add(child);
        }

        level = next;
    }

    return -1;
}

bool isEssential(BodyJoint joint)
{
    switch (joint)
    {
        case BodyJoint::LowerSpine:
        case BodyJoint::MiddleSpine:
        case BodyJoint::UpperSpine:
        case BodyJoint::Neck:
        case BodyJoint::LeftClavicle:
        case BodyJoint::RightClavicle:
        case BodyJoint::LeftBall:
        case BodyJoint::RightBall:
            return false;
        default:
            return true;
    }
}

Vector<BodyJoint> HumanoidBones::missing() const
{
    auto result = Vector<BodyJoint> {};

    for (auto joint: bodyJoints())
    {
        if (!has(joint))
            result.add(joint);
    }

    return result;
}

Vector<BodyJoint> HumanoidBones::missingEssentials() const
{
    auto result = Vector<BodyJoint> {};

    for (auto joint: missing())
    {
        if (isEssential(joint))
            result.add(joint);
    }

    return result;
}

bool HumanoidBones::canBePosed() const
{
    return missingEssentials().empty();
}

HumanoidBones findHumanoidBones(const Model& model, int firstNode)
{
    auto first = std::max(firstNode, 0);
    auto exact = bonesNamedExactly(model, first);

    if (isSurelyFirst(model, exact, first))
        return exact;

    auto body = BoneSearch {model, first}.firstBody();
    return isBetterThanExact(body, exact) ? body : exact;
}

void nameBodyNodes(Model& model, const HumanoidBones& bones)
{
    for (auto joint: bodyJoints())
    {
        auto node = bones.nodeOf(joint);

        if (node < 0 || node >= model.nodes.size())
            continue;

        for (auto& other: model.nodes)
        {
            if (other.name == nodeNameOf(joint))
                other.name += "_other";
        }

        model.nodes[node].name = nodeNameOf(joint);
    }
}
} // namespace EACPModels
