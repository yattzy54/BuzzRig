// Plugin entry for the BuzzRigSynth satellite (VST3 / AU / Standalone).
#include "satellite/SynthSatelliteProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new buzzrig::satellite::SynthSatelliteProcessor(); }
