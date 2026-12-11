#include "AMESoundCueAuthoring.h"

#include "Sound/SoundCue.h"
#include "Sound/SoundNodeMixer.h"
#include "Sound/SoundNodeModulator.h"
#include "Sound/SoundNodeRandom.h"
#include "Sound/SoundNodeWavePlayer.h"
#include "Sound/SoundWave.h"

namespace
{
    // Fills the node's first empty input or adds one, and gives its index. UE 5.8 USoundNode::InsertChildNode makes
    // the editor pin and keeps a mixer's volumes and a random node's weights in step with the children.
    int32 AddChild(USoundNode& Node, USoundNode* Child)
    {
        int32 Index = Node.ChildNodes.IndexOfByPredicate([](const USoundNode* Each) { return !Each; });
        if (Index == INDEX_NONE)
        {
            Index = Node.ChildNodes.Num();
            Node.InsertChildNode(Index);
        }
        if (!Node.ChildNodes.IsValidIndex(Index)) return INDEX_NONE;
        Node.ChildNodes[Index] = Child;
        return Index;
    }
}

bool UAMESoundCueAuthoring::AddCueLayer(USoundCue* Cue, const TArray<USoundWave*>& Waves, float Volume, float PitchMin,
    float PitchMax, bool bReset)
{
    if (!Cue || Waves.IsEmpty() || Waves.Contains(nullptr) || Volume <= 0.f || PitchMin <= 0.f || PitchMax < PitchMin)
        return false;
    Cue->Modify();
    if (bReset) Cue->ResetGraph();
    auto* Mixer = Cast<USoundNodeMixer>(Cue->FirstNode);
    if (!Mixer)
    {
        if (Cue->FirstNode) return false;
        Cue->FirstNode = Mixer = Cue->ConstructSoundNode<USoundNodeMixer>();
    }

    auto* Random = Cue->ConstructSoundNode<USoundNodeRandom>();
    Random->bRandomizeWithoutReplacement = true;
    for (USoundWave* Wave : Waves)
    {
        auto* Player = Cue->ConstructSoundNode<USoundNodeWavePlayer>();
        Player->SetSoundWave(Wave);
        if (AddChild(*Random, Player) == INDEX_NONE) return false;
    }
    // An input left empty would be picked as silence.
    for (int32 Index = Random->ChildNodes.Num() - 1; Index >= 0; --Index)
        if (!Random->ChildNodes[Index]) Random->RemoveChildNode(Index);
    auto* Modulator = Cue->ConstructSoundNode<USoundNodeModulator>();
    Modulator->PitchMin = PitchMin;
    Modulator->PitchMax = PitchMax;
    Modulator->VolumeMin = Modulator->VolumeMax = 1.f;
    const int32 Layer = AddChild(*Modulator, Random) == INDEX_NONE ? INDEX_NONE : AddChild(*Mixer, Modulator);
    if (!Mixer->InputVolume.IsValidIndex(Layer)) return false;
    Mixer->InputVolume[Layer] = Volume;

    Cue->LinkGraphNodesFromSoundNodes();
    Cue->MarkPackageDirty();
    return true;
}
