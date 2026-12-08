#pragma once
#include "network_sd_member.hpp"
#include <stratosphere/usb/usb_launch_content.hpp>
namespace ams::usb::content {
struct SdLaunchPacket {
    LaunchContent content;
    u32 count;
    u32 tag;
    nexus_sdnet::Member members[MaxLaunchAddOns+2];
};
constexpr u32 SdPacketTag=0x31444e53;
}
