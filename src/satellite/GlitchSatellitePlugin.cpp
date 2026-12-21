// Plugin entry for the BuzzRigGlitch satellite (VST3 / AU / Standalone; CLAP is wired later on the same sources).
#include "satellite/GlitchSatelliteProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new buzzrig::satellite::GlitchSatelliteProcessor(); }
