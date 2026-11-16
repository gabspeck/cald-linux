#pragma once

#include <QtGlobal>

namespace bench {

/*
 * Fixed single-thread calibration workload: the operations a lookup spends
 * its time on (zlib inflate of 64 KiB blocks, XML parsing, rich-text building
 * and layout) over deterministic synthetic data, so calibration needs no
 * corpus and gives the same work on every machine. Returns nanoseconds.
 */
qint64 runCalibrationWorkload();

}
