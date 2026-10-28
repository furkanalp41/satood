/********************************* TRICK HEADER *******************************
PURPOSE: (TelemetryBus implementation)
*******************************************************************************/
#include "telemetry/include/TelemetryBus.hh"

TelemetryBus::TelemetryBus() { clear(); }

void TelemetryBus::clear() {
    for (double& v : value) v = 0.0;
    fault_active = 0;
    fault_id = -1;
    fault_family = FF_NONE;
    fault_target = -1;
    fault_severity = 0.0;
}

void TelemetryBus::pack(const MeasurementFrame& meas) {
    for (int i = 0; i < CH_COUNT; ++i) value[i] = meas.value[i];
}
