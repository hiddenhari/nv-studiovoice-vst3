#include "dry.hpp"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "public.sdk/source/vst/vsteditcontroller.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "base/source/fstreamer.h"
#include <atomic>
#ifdef VOICE_LIVE
#include "session.hpp"
#include "editor.hpp"
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {
#ifdef VOICE_LIVE
const FUID processorId(0x4F191D81,0x54384354,0x93788427,0x97BC6430);
const FUID controllerId(0x0A2535C4,0x26AE4119,0xA0B4CA16,0xFA78B20E);
#define VOICE_NAME "NV Studio Voice (Experimental)"
#else
#define VOICE_NAME "NV Studio Voice (Dry)"
const FUID processorId(0xD5150381,0x324847FA,0x82A4436A,0x1FF3A701);
const FUID controllerId(0x9C122CEB,0x282B441A,0x8986BD21,0xC11E93C0);
#endif
constexpr ParamID bypassId = 1;

bool readState(IBStream* stream, int32& value) {
    IBStreamer reader(stream, kLittleEndian);
    int32 version;
    return stream && reader.readInt32(version) && version == 1 &&
           reader.readInt32(value) && (value == 0 || value == 1);
}

class Controller final : public EditController {
public:
#ifdef VOICE_LIVE
    voice::Link::Clip clip;
    tresult receiveText(const char8* text) override {
        if(auto found=voice::Link::find(text)) {
            clip=std::move(found);
            return kResultOk;
        }
        return kResultFalse;
    }
    IPlugView* PLUGIN_API createView(FIDString type) override {
        if(!type || std::strcmp(type,ViewType::kEditor)) return nullptr;
        sendTextMessage("voice.request");
        return new voice::Editor(this,clip);
    }
#endif
    static FUnknown* create(void*) { return static_cast<IEditController*>(new Controller); }
    tresult PLUGIN_API initialize(FUnknown* context) override {
        auto result = EditController::initialize(context);
        if (result != kResultOk) return result;
        parameters.addParameter(STR16("Bypass"), nullptr, 1, 0,
            ParameterInfo::kCanAutomate | ParameterInfo::kIsBypass, bypassId);
        return kResultOk;
    }
    tresult PLUGIN_API setComponentState(IBStream* stream) override {
        int32 value;
        return readState(stream, value) ? setParamNormalized(bypassId, value) : kResultFalse;
    }
};

class Processor final : public AudioEffect {
    std::atomic<int32> bypass{0};
    voice::DryPath<float> dry32[2];
    voice::DryPath<double> dry64[2];
#ifdef VOICE_LIVE
    voice::Session session;
    voice::Timeline timeline;
    voice::Link link;
#endif

    template<class T>
    tresult copyBus(ProcessData& data, T** in, T** out, voice::DryPath<T>* paths) {
        const auto channels = data.inputs[0].numChannels;
        const auto flags = data.inputs[0].silenceFlags;
        if (channels < 1 || channels > 2 || channels != data.outputs[0].numChannels || !out)
            return kInvalidArgument;
        for (int c = 0; c < channels; ++c) {
            bool silent = (flags & (1ull << c)) != 0;
            if (!out[c] || (!silent && (!in || !in[c]))) return kInvalidArgument;
#ifdef VOICE_LIVE
            if(session.active && channels==1) {
                auto& clip=*link.clip;
                bool dry=bypass.load()!=0 || data.processMode!=kRealtime;
                timeline.process(*session.shared,silent?nullptr:in[c],out[c],data.numSamples,
                                 dry,&clip);
                clip.misses=unsigned(timeline.misses);
                clip.status=session.shared->recovering ? voice::Capture::recovering :
                    dry ? voice::Capture::bypassed : timeline.available ?
                    voice::Capture::ready : voice::Capture::waiting;
                data.outputs[0].silenceFlags=0;
                return kResultOk;
            }
#endif
            paths[c].process(silent ? nullptr : in[c], out[c], data.numSamples, silent);
        }
        data.outputs[0].silenceFlags = flags;
        return kResultOk;
    }
public:
    Processor() { setControllerClass(controllerId); }
#ifdef VOICE_LIVE
    template<unsigned Slot> static FUnknown* make(void*) {
        auto p=new Processor;
        p->link.clip->effect=Slot;
        return static_cast<IAudioProcessor*>(p);
    }
#endif
#ifdef VOICE_LIVE
    tresult receiveText(const char8* text) override {
        if(!std::strcmp(text,"voice.request")) return sendTextMessage(link.id.c_str());
        return kResultFalse;
    }
    tresult PLUGIN_API connect(IConnectionPoint* peer) override {
        auto result=AudioEffect::connect(peer);
        if(result==kResultOk) sendTextMessage(link.id.c_str());
        return result;
    }
    tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override {
        auto result=AudioEffect::setupProcessing(setup);
        if(result!=kResultOk) return result;
        session.close();
        SpeakerArrangement layout{};
        if(setup.processMode==kRealtime && setup.sampleRate==48000 &&
           getBusArrangement(kInput,0,layout)==kResultOk && layout==SpeakerArr::kMono)
            session.open(link.clip->effect);
        timeline.reset();
        link.clip->stop();
        link.clip->status=session.active?voice::Capture::waiting:voice::Capture::unavailable;
        return kResultOk;
    }
    uint32 PLUGIN_API getLatencySamples() override { return session.active?voice::latency:0; }
    tresult PLUGIN_API setProcessing(TBool state) override {
        if(state) timeline.reset();
        else {
            link.clip->stop();
            link.clip->status=session.active?voice::Capture::waiting:voice::Capture::unavailable;
        }
        return kResultOk;
    }
    tresult PLUGIN_API terminate() override {
        link.clip->stop();
        link.clip->status=voice::Capture::unavailable;
        session.close();
        return AudioEffect::terminate();
    }
#endif
    static FUnknown* create(void*) { return static_cast<IAudioProcessor*>(new Processor); }
    tresult PLUGIN_API initialize(FUnknown* context) override {
        auto result = AudioEffect::initialize(context);
        if (result != kResultOk) return result;
        addAudioInput(STR16("Microphone"), SpeakerArr::kMono);
        addAudioOutput(STR16("Output"), SpeakerArr::kMono);
        return kResultOk;
    }
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* in, int32 ni,
                                         SpeakerArrangement* out, int32 no) override {
        if (ni != 1 || no != 1 || !in || !out || *in != *out ||
            (*in != SpeakerArr::kMono && *in != SpeakerArr::kStereo)) return kResultFalse;
        return AudioEffect::setBusArrangements(in, ni, out, no);
    }
    tresult PLUGIN_API canProcessSampleSize(int32 size) override {
        return size == kSample32 || size == kSample64 ? kResultTrue : kResultFalse;
    }
    tresult PLUGIN_API getState(IBStream* stream) override {
        IBStreamer writer(stream, kLittleEndian);
        return stream && writer.writeInt32(1) && writer.writeInt32(bypass.load())
            ? kResultOk : kResultFalse;
    }
    tresult PLUGIN_API setState(IBStream* stream) override {
        int32 value;
        if (!readState(stream, value)) return kResultFalse;
        bypass.store(value);
        return kResultOk;
    }
    tresult PLUGIN_API process(ProcessData& data) override {
        // Retain the last automation point for this block.
        if (auto changes = data.inputParameterChanges) {
            for (int32 i = 0; i < changes->getParameterCount(); ++i) {
                auto q = changes->getParameterData(i);
                int32 offset;
                ParamValue value;
                if (q && q->getParameterId() == bypassId && q->getPointCount() &&
                    q->getPoint(q->getPointCount()-1, offset, value) == kResultOk)
                    bypass.store(value >= 0.5);
            }
        }
        if (!data.numSamples || !data.numInputs || !data.numOutputs) return kResultOk;
        if (data.numSamples < 0 || !data.inputs || !data.outputs) return kInvalidArgument;
        if (data.symbolicSampleSize == kSample64)
            return copyBus(data, data.inputs[0].channelBuffers64, data.outputs[0].channelBuffers64, dry64);
        if (data.symbolicSampleSize == kSample32)
            return copyBus(data, data.inputs[0].channelBuffers32, data.outputs[0].channelBuffers32, dry32);
        return kInvalidArgument;
    }
};
}

BEGIN_FACTORY_DEF("Local Audio", "", "")
#ifdef VOICE_LIVE
#define FX(i,title,key,v,m,d) \
    { const FUID id = i==0 ? processorId : FUID(0xC9417683,0x1D594809,0xBB210460,0x328D0700+i); \
      DEF_CLASS2(INLINE_UID_FROM_FUID(id), PClassInfo::kManyInstances, \
        kVstAudioEffectClass, "NV " title, 0, "Fx", "0.2.0", kVstVersionString, Processor::make<i>) }
#include "effects.inc"
#undef FX
#else
DEF_CLASS2(INLINE_UID_FROM_FUID(processorId), PClassInfo::kManyInstances,
           kVstAudioEffectClass, VOICE_NAME, 0, "Fx", "0.1.0",
           kVstVersionString, Processor::create)
#endif
DEF_CLASS2(INLINE_UID_FROM_FUID(controllerId), PClassInfo::kManyInstances,
           kVstComponentControllerClass, "NV Studio Voice Controller", 0, "",
           "0.1.0", kVstVersionString, Controller::create)
END_FACTORY
