// SPDX-License-Identifier: GPL-2.0-only
// The test runner includes the real CreateUsbRoutingBackup body after these storage doubles.
#define R_THROW(x) return (x)
namespace sf {
struct OutBuffer {
    void *data;
    size_t size;
    void* GetPointer() const {return data;}
    size_t GetSize() const {return size;}
};
}
namespace ams::ncm {
namespace {
std::mutex g_title_map_mutex;
struct ScratchScope { ~ScratchScope() {} };
constexpr char TitleMapMountName[]="map";
using ContentId=u32;
constexpr ContentId InvalidContentId=0;
struct Title {u64 program_id;};
struct Route {u64 program_id; ContentId meta_content_id,control_content_id,program_content_id;};
Title g_title_map_scratch[1];
Route g_title_content_map_scratch[1];
struct PreflightInput {
    u32 journal{},mount{},open_locations{},load_locations{},title_count{1},route_count{1};
    bool title_map{true},routes{true};
    u32 missing_location{};
} input;
Result CheckNoPendingRepair(){return input.journal;}
struct UsbMapWriteLease {Result Open(const char*){return input.mount;}};
bool ReadTitleMap(Title*,u32*n){*n=input.title_count;return input.title_map;}
bool ReadTitleContentMap(Route*,u32*n){*n=input.route_count;return input.routes;}
Result LoadContentLocations(){return input.open_locations;}
struct Locations {
    Result Load(bool){return input.load_locations;}
    bool Has(ContentId id){return input.missing_location!=id;}
} locations;
Locations* g_locations=&locations;
}
