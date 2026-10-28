/********************************* TRICK HEADER *******************************
PURPOSE: (Flat telemetry frame recorded by Trick DR at 1 Hz plus root-cause fault labels)
LIBRARY DEPENDENCIES: ((telemetry/src/TelemetryBus.cpp))
*******************************************************************************/
// Channel order/ids come from the generated channels_gen.hh (configs/channels.yaml, ADR-002).
// Label fields are ground truth for evaluation only - never model inputs (ARCHITECTURE 7.2).
#ifndef SATOOD_TELEMETRY_BUS_HH
#define SATOOD_TELEMETRY_BUS_HH

#include "common/include/interfaces.hh"
#include "telemetry/include/channels_gen.hh"

class TelemetryBus {
public:
    double value[CH_COUNT];  /* (--) channel values, units per configs/channels.yaml */

    int fault_active;        /* (--) 1 while a root-cause fault is active */
    int fault_id;            /* (--) FaultSpec id, -1 if none */
    int fault_family;        /* (--) FaultFamily, FF_NONE if none */
    int fault_target;        /* (--) ChannelId or ComponentId, -1 if none */
    double fault_severity;   /* (--) normalized severity (ADR-005) */

    TelemetryBus();
    void clear();
    // (1.0, "scheduled") at P80 from t = 0: copy the (possibly faulted) measurement frame.
    void pack(const MeasurementFrame& meas);
};

#endif
