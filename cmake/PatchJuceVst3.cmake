# JUCE's VST3 wrapper forwards only the last automation point of a block and drops its sample offset.
# This adds one call per point so slot recalls keep the host's timing. Fails loudly if JUCE changes.
set(f "${juce_SOURCE_DIR}/modules/juce_audio_plugin_client/juce_audio_plugin_client_VST3.cpp")
file(READ "${f}" src)
if(NOT src MATCHES "contourTimedParameter")
  set(anchor "if (const auto change = getPointFromQueue (paramQueue, numPoints - 1))")
  string(FIND "${src}" "${anchor}" pos)
  if(pos EQUAL -1)
    message(FATAL_ERROR "JUCE VST3 wrapper changed: cannot apply the sample-offset patch")
  endif()
  string(REPLACE "${anchor}" "if (auto* timed = comPluginInstance->getParamForVSTParamID (vstParamID))
                    for (Steinberg::int32 point = 0; point < numPoints; ++point)
                        if (const auto c = getPointFromQueue (paramQueue, point))
                            contourTimedParameter (*pluginInstance, *timed, (int) c->offsetSamples, (float) c->value);

                ${anchor}" src "${src}")
  set(include_anchor "#include <juce_core/system/juce_CompilerWarnings.h>")
  string(FIND "${src}" "${include_anchor}" pos)
  if(pos EQUAL -1)
    message(FATAL_ERROR "JUCE VST3 wrapper changed: include anchor missing")
  endif()
  string(REPLACE "${include_anchor}" "${include_anchor}
namespace juce { class AudioProcessor; class AudioProcessorParameter; }
void contourTimedParameter (juce::AudioProcessor&, juce::AudioProcessorParameter&, int sampleOffset, float value);" src "${src}")
  file(WRITE "${f}" "${src}")
endif()
