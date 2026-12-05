// SPDX-License-Identifier: BSD-3-Clause
#include <gtest/gtest.h>
#include <amdgpu_drm.h>
#include <cstdlib>
#include <optional>
#include <string>
#include "backend/drm/amdgpu_boost.h"

namespace {
int deviceQueries = 0;
int contextRequests = 0;

class AmdgpuBoostTest : public testing::Test {
    std::optional<std::string> previous;
    void SetUp() override {
        if (const char *value = std::getenv("CUTEFISH_AMDGPU_BOOST")) previous = value;
        unsetenv("CUTEFISH_AMDGPU_BOOST");
        deviceQueries = contextRequests = 0;
    }
    void TearDown() override {
        if (previous) setenv("CUTEFISH_AMDGPU_BOOST", previous->c_str(), 1);
        else unsetenv("CUTEFISH_AMDGPU_BOOST");
    }
};
}

// No real device is opened or changed, even when the opt-in path is tested.
extern "C" int __wrap_drmCommandWrite(int, unsigned long command, void *data, unsigned long) {
    ++deviceQueries;
    if (command != DRM_AMDGPU_INFO) return -1;
    auto *request = static_cast<drm_amdgpu_info *>(data);
    auto *info = reinterpret_cast<drm_amdgpu_info_device *>(request->return_pointer);
    info->family = AMDGPU_FAMILY_NV;
    return 0;
}
extern "C" int __wrap_drmCommandWriteRead(int, unsigned long, void *, unsigned long) {
    ++contextRequests;
    return -1; // Refuse allocation; no timer or boost worker is started.
}

TEST_F(AmdgpuBoostTest, DefaultDoesNotTouchTheDevice) {
    EXPECT_EQ(cutefish::backend::AmdgpuBoost::create(-1), nullptr);
    EXPECT_EQ(deviceQueries, 0);
    EXPECT_EQ(contextRequests, 0);
}
TEST_F(AmdgpuBoostTest, DisabledOrUnrecognizedValuesDoNotTouchTheDevice) {
    for (const char *value : {"", "0", "false", "true", "01", "1extra"}) {
        setenv("CUTEFISH_AMDGPU_BOOST", value, 1);
        EXPECT_EQ(cutefish::backend::AmdgpuBoost::create(-1), nullptr);
    }
    EXPECT_EQ(deviceQueries, 0);
    EXPECT_EQ(contextRequests, 0);
}
TEST_F(AmdgpuBoostTest, ExplicitOptInReachesTheExistingDeviceChecks) {
    setenv("CUTEFISH_AMDGPU_BOOST", "1", 1);
    EXPECT_EQ(cutefish::backend::AmdgpuBoost::create(-1), nullptr);
    EXPECT_EQ(deviceQueries, 1);
    EXPECT_EQ(contextRequests, 1);
}
