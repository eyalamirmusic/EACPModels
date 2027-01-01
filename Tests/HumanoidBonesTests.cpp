#include "RagdollTestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <initializer_list>
#include <string>

using namespace nano;
using namespace EACPModels;

namespace
{
// A node for each name, each hung from the one before it.
int addBoneChain(Model& model,
                 int parent,
                 std::initializer_list<std::string_view> names)
{
    for (auto name: names)
    {
        auto node = Node {};
        node.name = name;
        node.parent = parent;
        node.local.translation = {0.f, 0.1f, 0.f};

        auto index = model.nodes.size();

        if (parent >= 0)
            model.nodes[parent].children.add(index);

        model.nodes.add(node);
        parent = index;
    }

    return parent;
}

int boneNode(const Model& model, std::string_view name)
{
    auto node = findNode(model, name);
    check(node >= 0, std::string {name});
    return node;
}

void checkBone(const Model& model,
               const HumanoidBones& bones,
               BodyJoint joint,
               std::string_view name)
{
    auto node = bones.nodeOf(joint);
    auto found = node < 0 ? std::string {"nothing"} : model.nodes[node].name;
    check(found == name,
          std::string {nodeNameOf(joint)} + " is " + found + ", not "
              + std::string {name});
}

void checkBones(const Model& model,
                const HumanoidBones& bones,
                std::initializer_list<std::string_view> names)
{
    auto joint = bodyJoints().begin();

    for (auto name: names)
        checkBone(model, bones, *joint++, name);
}

Model mixamoCharacter(const std::string& prefix)
{
    auto model = Model {};
    auto hips = addBoneChain(model, -1, {"Armature", prefix + "Hips"});
    auto chest = addBoneChain(
        model, hips, {prefix + "Spine", prefix + "Spine1", prefix + "Spine2"});
    addBoneChain(
        model, chest, {prefix + "Neck", prefix + "Head", prefix + "HeadTop_End"});

    for (auto side: {std::string {"Left"}, std::string {"Right"}})
    {
        auto start = prefix + side;
        addBoneChain(model,
                     chest,
                     {start + "Shoulder",
                      start + "Arm",
                      start + "ForeArm",
                      start + "Hand",
                      start + "HandIndex1"});
        addBoneChain(model,
                     hips,
                     {start + "UpLeg",
                      start + "Leg",
                      start + "Foot",
                      start + "ToeBase",
                      start + "Toe_End"});
    }

    return model;
}

void checkMixamo(const std::string& prefix, BoneNaming naming)
{
    auto model = mixamoCharacter(prefix);
    auto bones = findHumanoidBones(model);
    check(bones.naming == naming, prefix);
    check(bones.missing().empty());
    checkBones(
        model,
        bones,
        {prefix + "Hips",         prefix + "Spine",         prefix + "Spine1",
         prefix + "Spine2",       prefix + "Neck",          prefix + "Head",
         prefix + "LeftShoulder", prefix + "RightShoulder", prefix + "LeftArm",
         prefix + "RightArm",     prefix + "LeftForeArm",   prefix + "RightForeArm",
         prefix + "LeftHand",     prefix + "RightHand",     prefix + "LeftUpLeg",
         prefix + "RightUpLeg",   prefix + "LeftLeg",       prefix + "RightLeg",
         prefix + "LeftFoot",     prefix + "RightFoot",     prefix + "LeftToeBase",
         prefix + "RightToeBase"});
}

Model ownCharacter()
{
    auto model = Model {};
    auto pelvis = addBoneChain(model, -1, {"root", "pelvis"});
    auto chest = addBoneChain(model, pelvis, {"spine_01", "spine_02", "spine_03"});
    addBoneChain(model, chest, {"neck_01", "head"});

    for (auto side: {std::string {"_l"}, std::string {"_r"}})
    {
        addBoneChain(model,
                     chest,
                     {"clavicle" + side,
                      "upperarm" + side,
                      "lowerarm" + side,
                      "hand" + side});
        addBoneChain(model,
                     pelvis,
                     {"thigh" + side, "calf" + side, "foot" + side, "ball" + side});
    }

    return model;
}

// Plain names, on a spine of the given joints.
Model characterWithSpine(std::initializer_list<std::string_view> spine)
{
    auto model = Model {};
    auto hips = addBoneChain(model, -1, {"Hips"});
    auto chest = addBoneChain(model, hips, spine);
    addBoneChain(model, chest, {"Neck", "Head"});

    for (auto side: {std::string {"Left"}, std::string {"Right"}})
    {
        addBoneChain(model, chest, {side + "Arm", side + "ForeArm", side + "Hand"});
        addBoneChain(model, hips, {side + "UpLeg", side + "Leg", side + "Foot"});
    }

    return model;
}
} // namespace

auto tHumanoidOwnNames = test("HumanoidBones/ownNamesResolveAsBefore") = []
{
    for (const auto& model: {ownCharacter(), RagdollTestHelpers::fighterModel()})
    {
        auto bones = findHumanoidBones(model);
        auto rig = makeBodyRig(model);
        check(bones.naming == BoneNaming::Unreal);
        check(bones.canBePosed());

        for (auto joint: bodyJoints())
        {
            check(bones.nodeOf(joint) == findNode(model, nodeNameOf(joint)));
            check(rig.nodeOf(joint) == bones.nodeOf(joint));
        }
    }
};

auto tHumanoidOwnPart = test("HumanoidBones/ownNamesNeedNoWholeBody") = []
{
    auto model = Model {};
    addBoneChain(model, -1, {"hand_l"});
    addBoneChain(model, -1, {"head"});

    auto bones = findHumanoidBones(model);
    check(bones.nodeOf(BodyJoint::LeftHand) == 0);
    check(bones.nodeOf(BodyJoint::Head) == 1);
    check(bones.missing().size() == bodyJointCount - 2);
};

auto tHumanoidMixamo = test("HumanoidBones/mixamo") = []
{
    for (auto prefix: {"mixamorig:", "mixamorig", "mixamorig1:", "mixamorig_"})
        checkMixamo(prefix, BoneNaming::Mixamo);
};

auto tHumanoidPlain = test("HumanoidBones/plainMotionCapture") = []
{
    checkMixamo("", BoneNaming::MotionCapture);
    checkMixamo("Actor:", BoneNaming::MotionCapture);
};

auto tHumanoidJointNames = test("HumanoidBones/namedAfterJoints") = []
{
    auto model = Model {};
    auto hips = addBoneChain(model, -1, {"Hips"});
    auto chest = addBoneChain(model, hips, {"Chest", "Chest2"});
    addBoneChain(model, chest, {"Neck", "Head"});

    for (auto side: {std::string {"Left"}, std::string {"Right"}})
    {
        addBoneChain(
            model,
            chest,
            {side + "Collar", side + "Shoulder", side + "Elbow", side + "Wrist"});
        addBoneChain(model,
                     hips,
                     {side + "Hip", side + "Knee", side + "Ankle", side + "Toe"});
    }

    auto bones = findHumanoidBones(model);
    check(bones.naming == BoneNaming::MotionCapture);
    check(bones.missing() == Vector<BodyJoint> {BodyJoint::MiddleSpine});
    checkBone(model, bones, BodyJoint::LeftClavicle, "LeftCollar");
    checkBone(model, bones, BodyJoint::LeftUpperArm, "LeftShoulder");
    checkBone(model, bones, BodyJoint::RightLowerArm, "RightElbow");
    checkBone(model, bones, BodyJoint::RightHand, "RightWrist");
    checkBone(model, bones, BodyJoint::LeftThigh, "LeftHip");
    checkBone(model, bones, BodyJoint::LeftBall, "LeftToe");
};

auto tHumanoidRigify = test("HumanoidBones/rigifyDeformBones") = []
{
    auto model = Model {};
    auto pelvis = addBoneChain(model, -1, {"rig", "DEF-spine"});
    auto chest = addBoneChain(
        model, pelvis, {"DEF-spine.001", "DEF-spine.002", "DEF-spine.003"});
    addBoneChain(model, chest, {"DEF-spine.004", "DEF-spine.005", "DEF-spine.006"});

    for (auto side: {std::string {".L"}, std::string {".R"}})
    {
        addBoneChain(model, pelvis, {"DEF-pelvis" + side});
        addBoneChain(model,
                     chest,
                     {"DEF-shoulder" + side,
                      "DEF-upper_arm" + side,
                      "DEF-upper_arm" + side + ".001",
                      "DEF-forearm" + side,
                      "DEF-forearm" + side + ".001",
                      "DEF-hand" + side});
        addBoneChain(model,
                     pelvis,
                     {"DEF-thigh" + side,
                      "DEF-thigh" + side + ".001",
                      "DEF-shin" + side,
                      "DEF-shin" + side + ".001",
                      "DEF-foot" + side,
                      "DEF-toe" + side});
    }

    addBoneChain(model, -1, {"hips", "thigh.L", "shin.L", "foot.L"});

    auto bones = findHumanoidBones(model);
    check(bones.naming == BoneNaming::Rigify);
    checkBones(model, bones, {"DEF-spine",       "DEF-spine.001",  "DEF-spine.002",
                              "DEF-spine.003",   "DEF-spine.004",  "DEF-spine.006",
                              "DEF-shoulder.L",  "DEF-shoulder.R", "DEF-upper_arm.L",
                              "DEF-upper_arm.R", "DEF-forearm.L",  "DEF-forearm.R",
                              "DEF-hand.L",      "DEF-hand.R",     "DEF-thigh.L",
                              "DEF-thigh.R",     "DEF-shin.L",     "DEF-shin.R",
                              "DEF-foot.L",      "DEF-foot.R",     "DEF-toe.L",
                              "DEF-toe.R"});
};

auto tHumanoidRigifyLoose = test("HumanoidBones/looseLimbsAreNotGuessed") = []
{
    auto model = Model {};
    addBoneChain(model, -1, {"DEF-spine", "DEF-spine.001", "DEF-spine.002"});
    addBoneChain(model, -1, {"DEF-thigh.L", "DEF-shin.L", "DEF-foot.L"});

    auto bones = findHumanoidBones(model);
    check(bones.naming == BoneNaming::None);
    check(bones.missing().size() == bodyJointCount);
};

auto tHumanoidUnity = test("HumanoidBones/unityAndVrm") = []
{
    auto check22 = [](const std::string& middle,
                      const std::string& left,
                      const std::string& right)
    {
        auto model = Model {};
        auto hips = addBoneChain(model, -1, {middle + "Hips"});
        auto chest = addBoneChain(
            model,
            hips,
            {middle + "Spine", middle + "Chest", middle + "UpperChest"});
        addBoneChain(model, chest, {middle + "Neck", middle + "Head"});

        for (const auto& side: {left, right})
        {
            addBoneChain(model,
                         chest,
                         {side + "Shoulder",
                          side + "UpperArm",
                          side + "LowerArm",
                          side + "Hand"});
            addBoneChain(model,
                         hips,
                         {side + "UpperLeg",
                          side + "LowerLeg",
                          side + "Foot",
                          side + "ToeBase"});
        }

        auto bones = findHumanoidBones(model);
        check(bones.naming == BoneNaming::Humanoid, middle);
        check(bones.missing().empty());
        checkBone(model, bones, BodyJoint::UpperSpine, middle + "UpperChest");
        checkBone(model, bones, BodyJoint::LeftClavicle, left + "Shoulder");
        checkBone(model, bones, BodyJoint::RightCalf, right + "LowerLeg");
    };

    check22("J_Bip_C_", "J_Bip_L_", "J_Bip_R_");
    check22("", "Left", "Right");
    check22("", "left", "right");
    check22("", "L_", "R_");
};

auto tHumanoidFingers = test("HumanoidBones/fingerRootsOfEachNaming") = []
{
    using Chain = std::initializer_list<std::string_view>;

    auto checkFingers = [](Chain index, Chain middle, Chain ring, Chain little)
    {
        auto model = Model {};
        auto hand = addBoneChain(model, -1, {"hand"});
        addBoneChain(model, hand, {"sword_middle", "ring_gem", "middle_guard"});

        auto finger = HandFinger::Index;

        for (auto chain: {index, middle, ring, little})
        {
            addBoneChain(model, hand, chain);
            auto root = findFingerRoot(model, hand, finger);
            auto wanted = *(chain.end() - 2);
            check(root >= 0 && model.nodes[root].name == wanted,
                  std::string {wanted});
            finger = static_cast<HandFinger>(static_cast<int>(finger) + 1);
        }
    };

    checkFingers({"index_metacarpal_l", "index_01_l", "index_02_l"},
                 {"middle_metacarpal_l", "middle_01_l", "middle_02_l"},
                 {"ring_01_l", "ring_02_l"},
                 {"pinky_01_l", "pinky_02_l"});
    checkFingers({"mixamorig:LeftHandIndex1", "mixamorig:LeftHandIndex2"},
                 {"mixamorig:LeftHandMiddle1", "mixamorig:LeftHandMiddle2"},
                 {"mixamorig:LeftHandRing1", "mixamorig:LeftHandRing2"},
                 {"mixamorig:LeftHandPinky1", "mixamorig:LeftHandPinky2"});
    checkFingers({"DEF-palm.01.R", "DEF-f_index.01.R", "DEF-f_index.02.R"},
                 {"DEF-palm.02.R", "DEF-f_middle.01.R", "DEF-f_middle.02.R"},
                 {"DEF-palm.03.R", "DEF-f_ring.01.R", "DEF-f_ring.02.R"},
                 {"DEF-palm.04.R", "DEF-f_pinky.01.R", "DEF-f_pinky.02.R"});
    checkFingers({"LeftIndexProximal", "LeftIndexIntermediate"},
                 {"Left Middle Proximal", "Left Middle Intermediate"},
                 {"leftRingProximal", "leftRingIntermediate"},
                 {"LeftLittleProximal", "LeftLittleIntermediate"});
    checkFingers({"J_Bip_R_Index1", "J_Bip_R_Index2"},
                 {"J_Bip_R_Middle1", "J_Bip_R_Middle2"},
                 {"J_Bip_R_Ring1", "J_Bip_R_Ring2"},
                 {"J_Bip_R_Little1", "J_Bip_R_Little2"});
    checkFingers({"LeftInHandIndex", "LeftHandIndex1", "LeftHandIndex2"},
                 {"LeftInHandMiddle", "LeftHandMiddle1", "LeftHandMiddle2"},
                 {"lefthandring1", "lefthandring2"},
                 {"LeftHandPinky1", "LeftHandPinky2"});

    auto fingerless = mixamoCharacter("mixamorig:");
    auto hand = boneNode(fingerless, "mixamorig:LeftHand");
    check(findFingerRoot(fingerless, hand, HandFinger::Middle) == -1);
    check(findFingerRoot(fingerless, -1, HandFinger::Middle) == -1);
};

auto tHumanoidSpines = test("HumanoidBones/spinesOfOtherLengths") = []
{
    auto two = characterWithSpine({"Spine", "Chest"});
    auto bones = findHumanoidBones(two);
    check(bones.canBePosed());
    checkBone(two, bones, BodyJoint::LowerSpine, "Spine");
    checkBone(two, bones, BodyJoint::MiddleSpine, "nothing");
    checkBone(two, bones, BodyJoint::UpperSpine, "Chest");

    auto four = characterWithSpine({"Spine", "Spine1", "Spine2", "Spine3"});
    bones = findHumanoidBones(four);
    checkBone(four, bones, BodyJoint::LowerSpine, "Spine");
    checkBone(four, bones, BodyJoint::MiddleSpine, "Spine2");
    checkBone(four, bones, BodyJoint::UpperSpine, "Spine3");

    auto one = characterWithSpine({"Spine"});
    bones = findHumanoidBones(one);
    checkBone(one, bones, BodyJoint::LowerSpine, "nothing");
    checkBone(one, bones, BodyJoint::UpperSpine, "Spine");
};

auto tHumanoidMissing = test("HumanoidBones/missingJointsAreReported") = []
{
    auto model = mixamoCharacter("mixamorig:");
    model.nodes[boneNode(model, "mixamorig:LeftHand")].name = "Hook";
    model.nodes[boneNode(model, "mixamorig:RightToeBase")].name = "Boot";

    auto bones = findHumanoidBones(model);
    check(bones.missing()
          == Vector<BodyJoint> {BodyJoint::LeftHand, BodyJoint::RightBall});
    check(bones.missingEssentials() == Vector<BodyJoint> {BodyJoint::LeftHand});
    check(!bones.canBePosed());

    check(findHumanoidBones(Model {}).missing().size() == bodyJointCount);
    check(findHumanoidBones(Model {}).naming == BoneNaming::None);
};

auto tHumanoidByHand = test("HumanoidBones/byHand") = []
{
    auto model = mixamoCharacter("mixamorig:");
    auto hook = boneNode(model, "mixamorig:LeftHand");
    auto helmet = addBoneChain(model, boneNode(model, "mixamorig:Neck"), {"Top"});
    model.nodes[hook].name = "Hook";
    addBoneChain(model, -1, {"hand_l"});

    auto bones = findHumanoidBones(model);
    bones.set(BodyJoint::LeftHand, hook);
    bones.set(BodyJoint::Head, helmet);
    check(bones.canBePosed());

    auto rig = makeBodyRig(model, bones);
    check(rig.nodeOf(BodyJoint::LeftHand) == hook);
    check(rig.nodeOf(BodyJoint::Head) == helmet);

    nameBodyNodes(model, bones);
    auto renamed = findHumanoidBones(model);
    check(renamed.naming == BoneNaming::Unreal);

    for (auto joint: bodyJoints())
        check(renamed.nodeOf(joint) == bones.nodeOf(joint));
};

auto tHumanoidBadNode = test("HumanoidBones/nodesOutOfTheModelAreLeftOut") = []
{
    auto model = ownCharacter();
    auto bones = findHumanoidBones(model);
    bones.set(BodyJoint::Head, model.nodes.size());
    check(!makeBodyRig(model, bones).has(BodyJoint::Head));
};

auto tHumanoidProps = test("HumanoidBones/propsAreNotBones") = []
{
    auto model = Model {};
    addBoneChain(model, -1, {"Head"});
    addBoneChain(model, -1, {"Statue", "LeftArm", "LeftForeArm", "LeftHand"});

    auto first = model.nodes.size();
    appendModel(model, mixamoCharacter(""));
    auto inHand = boneNode(model, "RightHand");
    addBoneChain(model, inHand, {"Hammer", "Head"});
    addBoneChain(model, inHand, {"Glove", "LeftHand"});

    auto bones = findHumanoidBones(model);
    check(bones.missing().empty());
    check(bones.nodeOf(BodyJoint::Head) == findNode(model, "Head", first));
    check(bones.nodeOf(BodyJoint::LeftUpperArm)
          == findNode(model, "LeftArm", first));
    check(bones.nodeOf(BodyJoint::LeftHand) == findNode(model, "LeftHand", first));
};

auto tHumanoidSkinned = test("HumanoidBones/skinnedBonesArePreferred") = []
{
    auto model = characterWithSpine({"Spine"});
    auto head = addBoneChain(model, boneNode(model, "Spine"), {"Neck", "Head"});

    auto skin = Skin {};
    skin.joints = {head - 1, head};
    model.skins.add(skin);

    auto bones = findHumanoidBones(model);
    check(bones.nodeOf(BodyJoint::Head) == head);
    check(bones.nodeOf(BodyJoint::Neck) == head - 1);
};

auto tHumanoidFirstNode = test("HumanoidBones/firstNodeIsRespected") = []
{
    auto checkPair = [](const Model& a, const Model& b)
    {
        auto model = a;
        auto second = appendModel(model, b).nodes;
        auto alone =
            Array<HumanoidBones, 2> {findHumanoidBones(a), findHumanoidBones(b)};
        auto bones = findHumanoidBones(model);
        auto later = findHumanoidBones(model, second);
        check(bones.naming == alone[0].naming);
        check(later.naming == alone[1].naming);

        for (auto joint: bodyJoints())
        {
            check(bones.nodeOf(joint) == alone[0].nodeOf(joint));
            check(later.nodeOf(joint) == alone[1].nodeOf(joint) + second);
            check(makeBodyRig(model, second).nodeOf(joint) == later.nodeOf(joint));
        }
    };

    checkPair(ownCharacter(), ownCharacter());
    checkPair(ownCharacter(), mixamoCharacter("mixamorig:"));
    checkPair(mixamoCharacter("mixamorig:"), ownCharacter());
    checkPair(mixamoCharacter("mixamorig:"), mixamoCharacter("mixamorig1:"));
};

auto tHumanoidRagdoll = test("HumanoidBones/ragdollFindsMixamoBones") = []
{
    auto model = RagdollTestHelpers::fighterModel();
    auto names = mixamoCharacter("mixamorig:");
    auto mixamo = findHumanoidBones(names);
    auto own = findHumanoidBones(model);

    for (auto joint: bodyJoints())
    {
        if (own.has(joint))
            model.nodes[own.nodeOf(joint)].name =
                names.nodes[mixamo.nodeOf(joint)].name;
    }

    auto bones = findHumanoidBones(model);
    check(bones.naming == BoneNaming::Mixamo);

    for (auto joint: bodyJoints())
        check(bones.nodeOf(joint) == own.nodeOf(joint));

    auto world = Physics::World {};
    check(Physics::Ragdoll::create(
              world, model, Physics::humanoidRagdoll(), restPose(model))
              .has_value());
};
