// Plugin entry for the BuzzRigShimmer satellite (VST3 / AU / Standalone).
#include "satellite/ShimmerSatelliteEditor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new buzzrig::satellite::ShimmerSatelliteProcessor(); }
