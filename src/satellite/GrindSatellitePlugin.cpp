// Plugin entry for the BuzzRigGrind satellite (VST3 / AU / Standalone).
#include "satellite/GrindSatelliteProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new buzzrig::satellite::GrindSatelliteProcessor(); }
