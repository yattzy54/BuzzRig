// Plugin entry for the BuzzRigTranspose satellite (VST3 / AU / Standalone).
#include "satellite/TransposeSatelliteProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new buzzrig::satellite::TransposeSatelliteProcessor(); }
