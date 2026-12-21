// Plugin entry point of BuzzRigMultivoicer (v3 stage 20).
#include "satellite/MultivoicerSatelliteProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new buzzrig::satellite::MultivoicerSatelliteProcessor();
}
