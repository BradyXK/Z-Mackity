// Minimal CLAP host: loads the built .clap, lists parameters, activates it and
// processes audio. Usage: ZMackityClapTest <path to Z-Mackity.clap>

#include <clap/clap.h>

#include <CoreFoundation/CoreFoundation.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <vector>

namespace
{
int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("  [%s] %s\n", ok ? " ok " : "FAIL", what);
    if (! ok)
        ++failures;
}

const void* hostGetExtension (const clap_host*, const char*) { return nullptr; }
void hostNoop (const clap_host*) {}

uint32_t eventsSize (const clap_input_events*) { return 0; }
const clap_event_header* eventsGet (const clap_input_events*, uint32_t) { return nullptr; }
bool eventsPush (const clap_output_events*, const clap_event_header*) { return true; }
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("usage: %s <plugin.clap>\n", argv[0]);
        return 2;
    }

    const std::string bundle = argv[1];
    std::string name = bundle.substr (bundle.find_last_of ('/') + 1);
    name = name.substr (0, name.rfind (".clap"));
    const std::string binary = bundle + "/Contents/MacOS/" + name;

    void* lib = dlopen (binary.c_str(), RTLD_LOCAL | RTLD_NOW);
    check (lib != nullptr, "dlopen bundle binary");
    if (! lib)
        return 1;

    auto* entry = (const clap_plugin_entry*) dlsym (lib, "clap_entry");
    check (entry != nullptr && clap_version_is_compatible (entry->clap_version), "clap_entry present, version compatible");
    check (entry->init (bundle.c_str()), "entry init");

    auto* factory = (const clap_plugin_factory*) entry->get_factory (CLAP_PLUGIN_FACTORY_ID);
    check (factory != nullptr && factory->get_plugin_count (factory) == 1, "factory has exactly one plugin");
    const auto* desc = factory->get_plugin_descriptor (factory, 0);
    std::printf ("       id=%s name=%s vendor=%s version=%s\n", desc->id, desc->name, desc->vendor, desc->version);
    check (std::strcmp (desc->id, "com.bradyxkdesigns.zmackity") == 0, "plugin id");

    clap_host host {};
    host.clap_version = CLAP_VERSION;
    host.name = "ZMackityClapTest";
    host.vendor = "test";
    host.url = "";
    host.version = "1";
    host.get_extension = hostGetExtension;
    host.request_restart = hostNoop;
    host.request_process = hostNoop;
    host.request_callback = hostNoop;

    const auto* plugin = factory->create_plugin (factory, &host, desc->id);
    check (plugin != nullptr && plugin->init (plugin), "create + init plugin");

    auto* paramsExt = (const clap_plugin_params*) plugin->get_extension (plugin, CLAP_EXT_PARAMS);
    const uint32_t count = paramsExt ? paramsExt->count (plugin) : 0;
    std::printf ("       %u parameters:", count);
    for (uint32_t i = 0; i < count; ++i)
    {
        clap_param_info info {};
        paramsExt->get_info (plugin, i, &info);
        std::printf ("%s %s", i ? "," : "", info.name);
    }
    std::printf ("\n");
    check (count >= 21, "all 21 plugin parameters exposed");

    auto* gui = (const clap_plugin_gui*) plugin->get_extension (plugin, CLAP_EXT_GUI);
    check (gui != nullptr && gui->is_api_supported (plugin, CLAP_WINDOW_API_COCOA, false), "GUI extension (Cocoa)");

    const double sr = 48000.0;
    const uint32_t frames = 512;
    check (plugin->activate (plugin, sr, frames, frames), "activate at 48 kHz");
    check (plugin->start_processing (plugin), "start processing");

    std::vector<float> inL (frames), inR (frames), outL (frames), outR (frames);
    float* inPtrs[2] = { inL.data(), inR.data() };
    float* outPtrs[2] = { outL.data(), outR.data() };
    clap_audio_buffer in {}, out {};
    in.data32 = inPtrs;
    in.channel_count = 2;
    out.data32 = outPtrs;
    out.channel_count = 2;

    clap_input_events inEvents { nullptr, eventsSize, eventsGet };
    clap_output_events outEvents { nullptr, eventsPush };

    clap_process proc {};
    proc.frames_count = frames;
    proc.steady_time = 0;
    proc.audio_inputs = &in;
    proc.audio_outputs = &out;
    proc.audio_inputs_count = 1;
    proc.audio_outputs_count = 1;
    proc.in_events = &inEvents;
    proc.out_events = &outEvents;

    bool finite = true;
    double inSq = 0, outSq = 0;
    for (int b = 0; b < 200; ++b)
    {
        for (uint32_t i = 0; i < frames; ++i)
        {
            const double t = (b * frames + i) / sr;
            inL[i] = inR[i] = (float) (0.25 * std::sin (2.0 * M_PI * 110.0 * t));
        }
        const auto status = plugin->process (plugin, &proc);
        finite = finite && status != CLAP_PROCESS_ERROR;
        for (uint32_t i = 0; i < frames; ++i)
        {
            finite = finite && std::isfinite (outL[i]) && std::isfinite (outR[i]);
            if (b > 100)
            {
                inSq += inL[i] * inL[i];
                outSq += outL[i] * outL[i];
            }
        }
        proc.steady_time += frames;
    }
    check (finite, "200 blocks processed, output finite");
    const double gainDb = 20.0 * std::log10 (std::sqrt (outSq / inSq));
    std::printf ("       110 Hz through default settings (LP 1 kHz + Mackity): %.2f dB\n", gainDb);
    check (std::fabs (gainDb) < 3.0, "default settings pass a 110 Hz tone near unity");

    plugin->stop_processing (plugin);
    plugin->deactivate (plugin);
    plugin->destroy (plugin);
    entry->deinit();

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILURES", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
