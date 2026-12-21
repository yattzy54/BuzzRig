// Plugin entry for the BuzzRigGate satellite (VST3 / AU / Standalone).
#include "satellite/GateSatelliteProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new buzzrig::satellite::GateSatelliteProcessor(); }
