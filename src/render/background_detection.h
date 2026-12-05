// SPDX-License-Identifier: BSD-3-Clause
#pragma once

namespace cutefish::render {
// Normalized live controls for conservative background classification.
struct BackgroundDetection {
    float sensitivity = .35f;
    float textProtection = 1;
    float imageProtection = 1;
    float neutralTolerance = .35f;
    float smoothing = .5f;
    bool operator==(const BackgroundDetection &) const = default;
};

} // namespace cutefish::render
