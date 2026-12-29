// The synth engines are ready-made ARM files, so they cannot run on a Mac. This stands in for
// core/synth: the screens work, the synths are silent, and a project keeps its synth settings and
// patch files.
#include "Synth.h"
#include "fileTransfer.h"
#include "mtStructs.h"
#include "ptfx_loader.h"
#include "synth_PolySynth.h"
#include "util.h"
#include "util_math.h"

#include "PolySynth/Instrument.h"
#include "PolySynth/Mixer.h"
#include "PolySynth/PatchPool.h"
#include "PolySynth/PatchStore.h"
#include "PolySynth/Synth.h"

#include "MidiAdapter.h"

namespace
{
class EmptyPatch final : public polysynth::Patch
{
  public:
    using Value = optional_paramvalue_t;
    Value getParamValue(int) const override { return std::nullopt; }
    tiny_optional<float> getParamValueEditMapped(int) const override { return std::nullopt; }
    void setParamValueEditMapped(int, tiny_optional<float>, ParamChangeSource) override {}
    Value getParamFinalValue(int) const override { return std::nullopt; }
    void setParamValue(int, Value, ParamChangeSource) override {}
    void subscribeParamUpdates(std::weak_ptr<ParamChangeListener>) override {}
    void unsubscribeParamUpdates(const ParamChangeListener&) override {}
    void startBatchUpdate() override {}
    void finishBatchUpdate() override {}
    Value getMacroValue(int) const override { return std::nullopt; }
    void setMacroValue(int, Value, tiny_optional<int>) override {}
    void setMacroModifier(int, int, tiny_optional<int>) override {}
    void setMacroModifierAmount(int, int, float) override {}
    tiny_optional<float> getMacroModifierAmount(int, int) override { return std::nullopt; }
    void clearMacroModifiers() override {}
    void changeMacroModifierAmount(int, int, paramvalue_t) override {}
    void setMacroBipolar(int, bool) override {}
    void setMacroDisplayName(int, std::string) override {}
    const polysynth::Sample* getSample(int) const override { return nullptr; }
    polysynth::LoadStatus loadSample(int, const std::string&) override { return {}; }
    const Metadata& getMetadata() const override { return metadata; }
    const Sequencer& getSequencer() const override { return sequencer; }
    void setSequence(const Sequencer::Sequence&, int) override {}
    void setSequencerConfig(const Sequencer::Config&) override {}

  private:
    Metadata metadata;
    Sequencer sequencer;
};

EmptyPatch emptyPatch;

class NoMidi final : public Midi
{
  public:
    bool isReadAvailable() override { return false; }
    void read() override {}
    void sendRealTime(MessageType) override {}
    void sendControlChange(uint8_t, uint8_t, uint8_t) override {}
    void sendProgramChange(uint8_t, uint8_t) override {}
    void sendAfterTouch(uint8_t, uint8_t) override {}
    void sendPolyPressure(uint8_t, uint8_t, uint8_t) override {}
    void sendPitchBend(int, uint8_t) override {}
    void sendNoteOn(uint8_t, uint8_t, uint8_t) override {}
    void sendNoteOff(uint8_t, uint8_t, uint8_t) override {}
};

NoMidi noMidi;

// The names and starting values of core/synth/Synth.cpp
constexpr std::array kTypeNames = { "ACD", "FAT", "VAP", "WTFM", "PERC", "WAVS", "CHIP" };
constexpr int kDefaultTypes[] = { 3, 0, 2, 0 };

std::string patchFile(const char* folder, int part)
{
    return std::string(folder) + "\\" + std::to_string(part) + polysynth::PatchStore::kFileExtension;
}
}

Synth::Synth() = default;
Synth::~Synth() = default;

void Synth::init(Platform* platform, std::function<tiny::optional<float>()>)
{
    filesystem = platform->getFileSystem();
    for (int part = 0; part < kSynthParts; part++)
    {
        initSynthPartSettings(part, mtProject.values.synthPart[part]);
    }
    updateToSettings(mtProject.values);
}

::Midi* Synth::getVirtualMidiPort()
{
    return &noMidi;
}

std::vector<std::string_view> Synth::getPatchList(int)
{
    return {};
}
bool Synth::loadPatch(int, const char*)
{
    return false;
}
bool Synth::savePatch(int, const char*)
{
    return false;
}
bool Synth::savePatch(int)
{
    return false;
}

void Synth::initPatch(int part) // without a file the Tracker starts with an empty patch
{
    parts[part].patchName = kInitPatchName;
    parts[part].patchDirty = false;
    filesystem->remove(patchFile(kWorkspaceFolder, part).c_str());
}

bool Synth::loadPatchFromWorkspace(int part, std::optional<std::string> overrideName)
{
    if (overrideName)
    {
        parts[part].patchName = std::move(*overrideName);
    }
    parts[part].patchDirty = false;
    return true;
}

void Synth::savePatchToWorkspace(int part)
{
    parts[part].patchDirty = false;
}

void Synth::saveDirtyWorkspacePatches()
{
    for (Part& part : parts)
    {
        part.patchDirty = false;
    }
}

void Synth::copyWorkspacePatches(const char* sourceProjectPath, const char* destinationProjectPath)
{
    for (int part = 0; part < kSynthParts; part++)
    {
        std::string source = patchFile(sourceProjectPath, part);
        std::string destination = patchFile(destinationProjectPath, part);
        if (filesystem->exists(source.c_str()))
        {
            cFileTransfer::copyFile(filesystem, source.c_str(), destination.c_str());
        }
        else
        {
            filesystem->remove(destination.c_str());
        }
    }
}

bool Synth::isAnyPatchDirty()
{
    return false;
}

void Synth::setVoiceCount(int, int) {}

int Synth::getMaxVoiceCount(int part)
{
    int others = 0;
    for (int i = 0; i < kSynthParts; i++)
    {
        others += i == part ? 0 : mtProject.values.synthPart[i].voiceCount;
    }
    return std::max(0, kSynthMaxVoices - others);
}

void Synth::setInstrumentType(int part, polysynth::InstrumentTypeId typeId)
{
    parts[part].instrumentTypeId = typeId;
}

std::string Synth::getInstrumentTypeName(int typeIdx)
{
    return kTypeNames[typeIdx];
}

int Synth::getInstrumentTypeIdx(int part)
{
    auto it = std::find(kSynthTypes.begin(), kSynthTypes.end(), parts[part].instrumentTypeId);
    return it == kSynthTypes.end() ? 0 : it - kSynthTypes.begin();
}

std::string Synth::getPatchName(int part)
{
    return parts[part].patchName;
}

std::string Synth::getSynthName(int part)
{
    return "Synth " + std::to_string(part + 1) + " (Off)";
}

std::string Synth::getParamFullName(int, int)
{
    return "Empty";
}

const char* Synth::getMacroKnobName(int)
{
    return nullptr;
}

int Synth::getSend(int, int)
{
    return 0;
}

polysynth::Patch& Synth::getPatch(int)
{
    return emptyPatch;
}

void Synth::triggerTestNote(int, int, bool) {}

void Synth::updateToSettings(const strMtValues& settings, bool)
{
    for (int part = 0; part < kSynthParts; part++)
    {
        setInstrumentType(part, kSynthTypes.at(settings.synthPart[part].synthType));
        parts[part].patchName = settings.synthPart[part].patchName;
    }
}

void Synth::initSynthPartSettings(int part, SynthPartSettings& settings)
{
    settings = {};
    settings.gainDb = part < 3 ? kGainDefault : -95;
    settings.voiceCount = part < 3 ? 1 : 0;
    settings.synthType = kDefaultTypes[part];
    snprintf(settings.patchName, std::size(settings.patchName), "%s", kInitPatchName);
}

void Synth::initSynthPartMacrosValues(int part, SynthPartSettings& settings)
{
    for (int macro = 0; macro < kSynthMacrosCount; macro++)
    {
        initSynthPartMacroValue(part, macro, settings);
    }
}

void Synth::initSynthPartMacroValue(int, int macroIdx, SynthPartSettings& settings)
{
    settings.macroValue[macroIdx] = kCCMinValue;
}

void Synth::validateSynthPartSettings(int part, SynthPartSettings& settings)
{
    bool bad = isOutOfRange<int>(settings.synthType, 0, std::ssize(kSynthTypes) - 1) ||
               isOutOfRange<int>(settings.voiceCount, 0, kSynthMaxVoices) ||
               isOutOfRange<float>(settings.gainDb, kGainSilence, kGainMax) ||
               isOutOfRange<float>(settings.panning, -kPanningMax, kPanningMax) ||
               isOutOfRange<float>(settings.reverbSend, 0, kSendMaxValue) ||
               isOutOfRange<float>(settings.delaySend, 0, kSendMaxValue);
    for (auto value : settings.macroValue)
    {
        bad = bad || isOutOfRange<int>(value, 0, kCCMaxValue);
    }
    if (bad)
    {
        initSynthPartSettings(part, settings);
    }
}

void PolySynth::init(Synth* synth)
{
    trackerSynth = synth;
}
void PolySynth::setGain(int, float) {}
void PolySynth::update(void) {}

//=======================================================================
// Effect plugins (.ptfx) are ARM code too
//=======================================================================
bool PtfxLoader::readHeader(const char*, PtfxHeader&)
{
    return false;
}
bool PtfxLoader::loadPlugin(
  const char*, PtfxHeader&, PtfxInitFunc&, PtfxSetParamFunc&, PtfxProcessBlockFunc&)
{
    return false;
}

extern uint8_t externalRamScratchBuff[];
uint8_t* PtfxLoader::getCodeBuffer()
{
    return externalRamScratchBuff;
}
void* PtfxLoader::getScratchBuffer()
{
    return externalRamScratchBuff + kPtfxScratchOffset;
}
uint32_t PtfxLoader::getMaxScratchSize()
{
    return kPtfxScratchTopOffset - kPtfxScratchOffset;
}
const PtfxHostApi* PtfxLoader::getHostApi()
{
    return nullptr;
}
