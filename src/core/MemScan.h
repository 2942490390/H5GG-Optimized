#ifndef JJ_Header_h
#define JJ_Header_h

//
//  MemScan.h  —— H5GG 内存搜索引擎（优化版 / Optimized）
//
//  优化要点 (相对于 H5GG v7.9 上游版本):
//   1) loadRegion 不再逐页 vm_read_overwrite 探测 + 整块 vm_remap，
//      改为「先整块 remap，失败则使用可复用分块缓冲区」的 RegionAccessor，
//      消除大区域扫描时的内存峰值（jetsam 崩溃主因）。
//   2) ScanData 用 memcpy 读取，避免未对齐访问/严格别名导致的未定义行为，
//      并让编译器自动向量化。
//   3) 结果集改为排序 vector（连续内存），替代每节点一次堆分配的 std::map，
//      getResults/getValues 从 O(n log n)+n 次分配降为 O(n) 零额外分配。
//   4) 搜索、邻近搜索加入结果上限与内存预算，超过阈值安全停止而非 OOM 崩溃。
//   5) JJWriteMemory 增加页保护缓存，setValue 高频写入不再反复调用 mach_vm_region。
//   6) 移除热路径上的 NSLog（原版 getValue 每次调用都打印，严重拖慢锁值脚本）。
//
//  必须使用 -fvisibility=hidden 编译，否则符号冲突容易崩溃（与原版相同）。
//

#pragma GCC diagnostic ignored "-Wdeprecated-register"

// 发布版关闭调试日志。需要调试时定义 JJ_DEBUG_LOG=1
#ifndef JJ_DEBUG_LOG
#define JJLog(...) do {} while (0)
#define JJScanLog(...) do {} while (0)
#else
#define JJLog(...) NSLog(__VA_ARGS__)
#define JJScanLog(...) NSLog(__VA_ARGS__)
#endif

#include <mach-o/dyld.h>
#include <mach/mach.h>
#include <sys/mman.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <vector>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <limits>
#include <pthread.h>
#include <mutex>

#include "vmtag.h"

using namespace std;

extern "C" kern_return_t mach_vm_region
(
     vm_map_t target_task,
     mach_vm_address_t *address,
     mach_vm_size_t *size,
     vm_region_flavor_t flavor,
     vm_region_info_t info,
     mach_msg_type_number_t *infoCnt,
     mach_port_t *object_name
 );

extern "C" kern_return_t mach_vm_protect
(
 vm_map_t target_task,
 mach_vm_address_t address,
 mach_vm_size_t size,
 boolean_t set_maximum,
 vm_prot_t new_protection
 );

// ---------------------------------------------------------------------------
// 类型定义（保持与上游一致，确保脚本兼容）
// ---------------------------------------------------------------------------
enum JJ_Search_Type
{
    JJ_Search_Type_Error,

    JJ_Search_Type_Double,
    JJ_Search_Type_ULong,
    JJ_Search_Type_SLong,
    JJ_Search_Type_Float,
    JJ_Search_Type_UInt,
    JJ_Search_Type_SInt,
    JJ_Search_Type_UShort,
    JJ_Search_Type_SShort,
    JJ_Search_Type_UByte,
    JJ_Search_Type_SByte,

    JJ_Search_Type_Max,
};

const int JJ_Search_Type_Len[] = {0,8,8,8,4,4,4,2,2,1,1};

typedef struct _addrRange{
    uint64_t start;
    uint64_t end;
} AddrRange;

// ---------------------------------------------------------------------------
// 模块表（真实 Mach-O image，而不是 vm region）
//
// v11 的指针链与内存页用 getRangesList2（vm region 列表）当模块表，
// 结果所有区域都叫进程名、基址也是区域起点，用户看到的是
// "Sky 0x104000000 +0x1F2A4" 这种毫无意义的结果。
// 这里直接遍历 dyld image，按 __TEXT..__LINKEDIT 的 vmaddr 计算真实区间，
// 名称取 image 路径最后一段 —— 这就是"动态识别出的模块名"。
// ---------------------------------------------------------------------------
struct H5GGImageRange {
    char     name[160];
    uint64_t start;      // 最低段起始（含 slide）
    uint64_t end;        // 最高段结束
    uint64_t header;     // mach_header 地址（= 模块基址）
};

static inline void H5GGBasename(const char* path, char* out, size_t cap)
{
    if (!out || cap == 0) return;
    out[0] = 0;
    if (!path) return;
    const char* slash = strrchr(path, '/');
    const char* n = slash ? slash + 1 : path;
    size_t i = 0;
    while (n[i] && i + 1 < cap) { out[i] = n[i]; i++; }
    out[i] = 0;
}

// 收集全部已加载 image（最多 maxCount 个），返回实际数量
static inline int H5GGCollectImages(H5GGImageRange* out, int maxCount)
{
    if (!out || maxCount <= 0) return 0;
    int n = 0;
    uint32_t total = _dyld_image_count();
    for (uint32_t i = 0; i < total && n < maxCount; i++) {
        const struct mach_header_64* hdr =
            (const struct mach_header_64*)_dyld_get_image_header(i);
        if (!hdr || hdr->magic != MH_MAGIC_64) continue;
        intptr_t slide = _dyld_get_image_vmaddr_slide(i);
        uint64_t lo = UINT64_MAX, hi = 0;

        const uint8_t* p = (const uint8_t*)(hdr + 1);
        for (uint32_t c = 0; c < hdr->ncmds; c++) {
            const struct load_command* lc = (const struct load_command*)p;
            if (lc->cmdsize < sizeof(struct load_command)) break;
            if (lc->cmd == LC_SEGMENT_64) {
                const struct segment_command_64* seg = (const struct segment_command_64*)lc;
                if (seg->vmsize) {
                    uint64_t s = (uint64_t)seg->vmaddr + (uint64_t)slide;
                    uint64_t e = s + (uint64_t)seg->vmsize;
                    if (s < lo) lo = s;
                    if (e > hi) hi = e;
                }
            }
            p += lc->cmdsize;
        }
        if (lo == UINT64_MAX || hi <= lo) continue;

        H5GGImageRange* r = &out[n++];
        H5GGBasename(_dyld_get_image_name(i), r->name, sizeof(r->name));
        r->start  = lo;
        r->end    = hi;
        r->header = (uint64_t)hdr;
    }
    return n;
}

// 地址所属 image（线性扫描，数量 ~200，UI 每屏 22 行完全够用）
static inline bool H5GGImageForAddress(uint64_t addr, H5GGImageRange* out)
{
    H5GGImageRange imgs[512];
    int n = H5GGCollectImages(imgs, 512);
    for (int i = 0; i < n; i++) {
        if (addr >= imgs[i].start && addr < imgs[i].end) {
            if (out) *out = imgs[i];
            return true;
        }
    }
    return false;
}

// 单条结果：连续内存布局，替代 std::map 节点
struct JJResultItem {
    void* address;
    int8_t type;
    JJResultItem() : address(NULL), type(0) {}
    JJResultItem(void* a, int8_t t) : address(a), type(t) {}
    bool operator < (const JJResultItem& o) const { return (uintptr_t)address < (uintptr_t)o.address; }
};

typedef struct _result_region{
    uint64_t region_base;
    uint32_t region_size;
    vector<uint32_t> slides;   // 升序，便于二分/分块
    vector<int8_t>  types;

    _result_region(uint64_t base, size_t size) {
        region_base = base;
        region_size = (uint32_t)size;
    }
} result_region;

typedef struct _result{
    vector<result_region*> regions;
    size_t count;
    size_t regionCount() const { return regions.size(); }
} Result;

// ---------------------------------------------------------------------------
// 安全阈值：防止搜索结果爆炸导致 jetsam/OOM 崩溃
// ---------------------------------------------------------------------------
static const size_t kJJMaxResults       = 4000000;   // 400 万条 ≈ 16MB slides
static const size_t kJJMaxRegions       = 8192;      // 区域数量上限
static const size_t kJJChunkSize        = 1 << 20;   // 分块读取 1MB
static const size_t kJJWriteCacheMax    = 4096;      // 页保护缓存条目上限
static const size_t kJJMaxScanRegionSize= 512 << 20; // 单次 remap 上限 512MB

// ---------------------------------------------------------------------------
// RegionAccessor: 统一的内存访问封装
//   优先 vm_remap（零拷贝）；失败时使用可复用分块缓冲区（有界内存）。
// ---------------------------------------------------------------------------
class RegionAccessor
{
    mach_port_t task;
    uint64_t base;
    uint64_t size;
    void* mapped;
    bool  remapped;
    vector<uint8_t> chunk;
    uint64_t chunkOffset;   // 当前块在 region 中的偏移
    size_t   chunkLen;

public:
    RegionAccessor(mach_port_t t) : task(t), base(0), size(0), mapped(NULL),
                                    remapped(false), chunkOffset(0), chunkLen(0) {}

    ~RegionAccessor() { close(); }

    bool open(uint64_t b, uint64_t s)
    {
        close();
        base = b;
        size = s;
        if (!s) return false;

        // 大区域直接走分块，避免整块 remap 占用巨大地址空间
        if (s <= kJJMaxScanRegionSize) {
            vm_address_t buffer = 0;
            vm_prot_t cur_prot = 0, max_prot = 0;
            kern_return_t kr = vm_remap(mach_task_self(), &buffer, (vm_size_t)s, 0,
                                        VM_FLAGS_ANYWHERE, task, (vm_address_t)b, false,
                                        &cur_prot, &max_prot, VM_INHERIT_NONE);
            if (kr == KERN_SUCCESS) {
                mapped = (void*)buffer;
                remapped = true;
                JJLog(@"loadRegion remap %p=>%p %llx", b, buffer, s);
                return true;
            }
            if (kr == KERN_NO_SPACE) {
                // 地址空间不足，不要抛异常（原版会 bad_alloc 崩溃）
                JJLog(@"loadRegion KERN_NO_SPACE, fallback to chunked");
            }
        }

        // 分块模式：按需读取，缓冲区固定 1MB
        try { chunk.resize(kJJChunkSize); }
        catch (...) { return false; }
        chunkOffset = 0;
        chunkLen = 0;
        remapped = false;
        return true;
    }

    // 取 [offset, offset+need) 的连续可读指针；available 返回从此指针起可用字节数
    const uint8_t* data(uint64_t offset, size_t need, size_t* available)
    {
        if (offset + need > size) return NULL;

        if (remapped) {
            if (available) *available = (size_t)(size - offset);
            return (const uint8_t*)mapped + offset;
        }

        if (chunk.empty()) return NULL;

        if (offset < chunkOffset || offset + need > chunkOffset + chunkLen) {
            // 重新装载一个以 offset 开头的块（页对齐读取更稳定）
            uint64_t start = offset & ~(uint64_t)(PAGE_SIZE - 1);
            uint64_t want = size - start;
            if (want > chunk.size()) want = chunk.size();

            vm_size_t outSize = 0;
            kern_return_t kr = vm_read_overwrite(task, (vm_address_t)start, (vm_size_t)want,
                                                 (vm_address_t)chunk.data(), &outSize);
            if (kr != KERN_SUCCESS || outSize == 0) {
                // 尝试逐字节退让：只读取 need 长度
                outSize = 0;
                kr = vm_read_overwrite(task, (vm_address_t)offset, (vm_size_t)need,
                                       (vm_address_t)chunk.data(), &outSize);
                if (kr != KERN_SUCCESS || outSize < need) return NULL;
                chunkOffset = offset;
                chunkLen = outSize;
            } else {
                chunkOffset = start;
                chunkLen = outSize;
            }
        }

        size_t inChunk = (size_t)(offset - chunkOffset);
        if (available) *available = chunkLen - inChunk;
        return chunk.data() + inChunk;
    }

    void close()
    {
        if (mapped) {
            if (remapped) vm_deallocate(mach_task_self(), (vm_address_t)mapped, (vm_size_t)size);
            mapped = NULL;
        }
        remapped = false;
        chunkOffset = 0;
        chunkLen = 0;
        // 保留 chunk 缓冲区复用，避免反复分配
    }
};

// ---------------------------------------------------------------------------
// 模板化匹配：memcpy 消除未对齐访问 & 严格别名 UB，便于自动向量化
// ---------------------------------------------------------------------------
template <typename T>
static inline T JJLoad(const uint8_t* p) { T v; memcpy(&v, p, sizeof(T)); return v; }

static inline bool JJMatch(const uint8_t* p, int type, const void* target, float tolerance)
{
    switch (type) {
        case JJ_Search_Type_Float: {
            float lo = JJLoad<float>((const uint8_t*)target) - tolerance;
            float hi = JJLoad<float>((const uint8_t*)target + sizeof(float)) + tolerance;
            float v  = JJLoad<float>(p);
            return v >= lo && v <= hi;
        }
        case JJ_Search_Type_Double: {
            double lo = JJLoad<double>((const uint8_t*)target) - tolerance;
            double hi = JJLoad<double>((const uint8_t*)target + sizeof(double)) + tolerance;
            double v  = JJLoad<double>(p);
            return v >= lo && v <= hi;
        }
        case JJ_Search_Type_SByte: {
            int8_t lo = JJLoad<int8_t>((const uint8_t*)target);
            int8_t hi = JJLoad<int8_t>((const uint8_t*)target + 1);
            int8_t v  = JJLoad<int8_t>(p);
            return v >= lo && v <= hi;
        }
        case JJ_Search_Type_UByte: {
            uint8_t lo = JJLoad<uint8_t>((const uint8_t*)target);
            uint8_t hi = JJLoad<uint8_t>((const uint8_t*)target + 1);
            uint8_t v  = JJLoad<uint8_t>(p);
            return v >= lo && v <= hi;
        }
        case JJ_Search_Type_SShort: {
            int16_t lo = JJLoad<int16_t>((const uint8_t*)target);
            int16_t hi = JJLoad<int16_t>((const uint8_t*)target + 2);
            int16_t v  = JJLoad<int16_t>(p);
            return v >= lo && v <= hi;
        }
        case JJ_Search_Type_UShort: {
            uint16_t lo = JJLoad<uint16_t>((const uint8_t*)target);
            uint16_t hi = JJLoad<uint16_t>((const uint8_t*)target + 2);
            uint16_t v  = JJLoad<uint16_t>(p);
            return v >= lo && v <= hi;
        }
        case JJ_Search_Type_SInt: {
            int32_t lo = JJLoad<int32_t>((const uint8_t*)target);
            int32_t hi = JJLoad<int32_t>((const uint8_t*)target + 4);
            int32_t v  = JJLoad<int32_t>(p);
            return v >= lo && v <= hi;
        }
        case JJ_Search_Type_UInt: {
            uint32_t lo = JJLoad<uint32_t>((const uint8_t*)target);
            uint32_t hi = JJLoad<uint32_t>((const uint8_t*)target + 4);
            uint32_t v  = JJLoad<uint32_t>(p);
            return v >= lo && v <= hi;
        }
        case JJ_Search_Type_SLong: {
            int64_t lo = JJLoad<int64_t>((const uint8_t*)target);
            int64_t hi = JJLoad<int64_t>((const uint8_t*)target + 8);
            int64_t v  = JJLoad<int64_t>(p);
            return v >= lo && v <= hi;
        }
        case JJ_Search_Type_ULong: {
            uint64_t lo = JJLoad<uint64_t>((const uint8_t*)target);
            uint64_t hi = JJLoad<uint64_t>((const uint8_t*)target + 8);
            uint64_t v  = JJLoad<uint64_t>(p);
            return v >= lo && v <= hi;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// JJMemoryEngine
// ---------------------------------------------------------------------------
class JJMemoryEngine
{
    mach_port_t task;
    Result* result;
    map<uint64_t,uint64_t> regions;
    bool firstScanDone;
    float float_tolerance;
    int lastNumberType;
    bool resultLimitHit;
    uint64_t rangeMask;                 // 搜索区域掩码

    // 页保护缓存：避免 setValue 高频调用反复 mach_vm_region
    struct ProtCacheEntry { uint64_t page; vm_prot_t prot; uint64_t stamp; };
    vector<ProtCacheEntry> protCache;
    uint64_t protStamp;

    // ------------------------------------------------------------------
    // 递归锁：搜索在串行后台队列，UI 会同时 getResults / readRows / 写值。
    // v11 最致命的崩溃就是 clearResults 直接 delete engine，而后台扫描还在用，
    // 以及主线程 getResultsVector 遍历时后台正在改写 result->regions。
    // 所有会触碰 result / protCache 的公开方法统一加锁。
    // ------------------------------------------------------------------
    mutable std::recursive_mutex mtx;

    void freeResults()
    {
        if (!result) return;
        for (size_t i = 0; i < result->regions.size(); i++) {
            result_region* r = result->regions[i];
            if (r) {
                vector<uint32_t>().swap(r->slides); // 真正释放容量
                vector<int8_t>().swap(r->types);
                delete r;
            }
        }
        vector<result_region*>().swap(result->regions);
        delete result;
        result = NULL;
    }

    bool readMemory(void* buf, uint64_t addr, size_t len)
    {
        vm_size_t size = 0;
        kern_return_t kr = vm_read_overwrite(this->task, (vm_address_t)addr, (vm_size_t)len,
                                             (vm_address_t)buf, &size);
        return (kr == KERN_SUCCESS && size == len);
    }

    bool writeMemory(void* address, const void* src, size_t len)
    {
        kern_return_t kr = vm_write(this->task, (vm_address_t)address,
                                    (vm_offset_t)src, (mach_msg_type_number_t)len);
        return kr == KERN_SUCCESS;
    }

    vm_prot_t cachedProtection(uint64_t address, bool* found)
    {
        uint64_t page = address & ~((uint64_t)PAGE_MASK);
        for (size_t i = 0; i < protCache.size(); i++) {
            if (protCache[i].page == page) {
                protCache[i].stamp = ++protStamp;
                *found = true;
                return protCache[i].prot;
            }
        }
        *found = false;
        return 0;
    }

    void cacheProtection(uint64_t address, vm_prot_t prot)
    {
        uint64_t page = address & ~((uint64_t)PAGE_MASK);
        ProtCacheEntry e;
        e.page = page; e.prot = prot; e.stamp = ++protStamp;
        if (protCache.size() < kJJWriteCacheMax) {
            protCache.push_back(e);
        } else {
            // 淘汰最久未使用项（线性扫描，缓存很小）
            size_t victim = 0;
            for (size_t i = 1; i < protCache.size(); i++)
                if (protCache[i].stamp < protCache[victim].stamp) victim = i;
            protCache[victim] = e;
        }
    }

    void invalidateProtection(uint64_t address)
    {
        uint64_t page = address & ~((uint64_t)PAGE_MASK);
        for (size_t i = 0; i < protCache.size(); i++)
            if (protCache[i].page == page) { protCache[i].stamp = 0; break; }
    }

    // 查找某个值在缓冲区（按步长 len 对齐）中的第一个命中位置
    uint64_t ScanData(uint64_t buffer, uint64_t size, const void* target, int type)
    {
        int len = JJ_Search_Type_Len[type];
        if (len <= 0 || size < (uint64_t)len) return 0;

        uint64_t p = buffer;
        uint64_t end = buffer + size - len;
        while (p <= end) {
            if (JJMatch((const uint8_t*)p, type, target, float_tolerance)) return p;
            p += len;
        }
        return 0;
    }

    // 统计缓冲区内命中位置（用于邻近搜索，避免为每次命中构造 map 节点）
    //
    // [v14 关键修复] buffer 是 RegionAccessor::data() 返回的**本进程**指针
    // （vm_remap 的映射地址或 chunk.data()），regionBase 是**目标进程**的远端地址。
    // v11~v13 用 (p - regionBase) 计算 slide —— 两个不同地址空间相减，结果是垃圾值，
    // 于是邻近搜索命中后写入的 slide 全部越界/错位，下一次以这些错误地址为中心再搜必然 0 命中。
    // 这正是"先 i32 搜 1 → 邻近 F32 搜 10.0 → 邻近 I64 搜 100 搜不到"的根因：
    // 第一次邻近写入的就是错误地址，第二次建立在错误地址之上。
    //
    // 正确做法：slide 必须是"相对 region 起始的偏移"。
    // 调用方传入 buffer 本身对应的 region 偏移 posBuffer，命中 p 的偏移 = posBuffer + (p - buffer)。
    size_t ScanMatches(uint64_t buffer, uint64_t size, const void* target, int type,
                       vector<uint32_t>& out, uint64_t posBuffer, size_t limit)
    {
        int len = JJ_Search_Type_Len[type];
        if (len <= 0 || size < (uint64_t)len) return 0;

        uint64_t p = buffer;
        uint64_t end = buffer + size - len;
        size_t count = 0;
        while (p <= end) {
            if (JJMatch((const uint8_t*)p, type, target, float_tolerance)) {
                out.push_back((uint32_t)(posBuffer + (p - buffer)));
                if (++count >= limit) break;
            }
            p += len;
        }
        return count;
    }

    void ScanRegion(AddrRange range, uint64_t base, uint64_t size, const void* target, int type)
    {
        if (resultLimitHit || result->count >= kJJMaxResults) { resultLimitHit = true; return; }
        int len = JJ_Search_Type_Len[type];

        RegionAccessor accessor(task);
        if (!accessor.open(base, size)) return;

        result_region* newRegion = NULL;
        uint64_t pos = 0;
        while (pos + (uint64_t)len <= size)
        {
            size_t available = 0;
            const uint8_t* p = accessor.data(pos, (size_t)len, &available);
            if (!p) break;

            uint64_t found = ScanData((uint64_t)p, available, target, type);
            if (!found) {
                // 跨块时 pos 需要推进到当前块末尾（按 len 对齐）
                uint64_t step = available - (available % (size_t)len);
                pos += step > 0 ? step : (uint64_t)len;
                continue;
            }

            uint64_t hitOffset = pos + (found - (uint64_t)p);
            uint64_t address = base + hitOffset;
            if (address < range.start || address >= range.end) {
                pos = hitOffset + len;
                continue;
            }

            if (!newRegion) newRegion = new result_region(base, (size_t)size);
            newRegion->slides.push_back((uint32_t)hitOffset);
            result->count++;
            if (result->count >= kJJMaxResults) { resultLimitHit = true; break; }

            pos = hitOffset + len;
        }

        if (newRegion) {
            newRegion->slides.shrink_to_fit();
            result->regions.push_back(newRegion);
        }
    }

    void FirstScan(AddrRange range, const void* target, int type)
    {
        vm_size_t regionSize = 0;
        vm_address_t regionBase = range.start;
        natural_t depth = 1;

        while (regionBase < range.end && regions.size() < kJJMaxRegions) {
            regionBase += regionSize;
            struct vm_region_submap_info_64 info = {0};
            mach_msg_type_number_t infoCnt = VM_REGION_SUBMAP_INFO_COUNT_64;
            kern_return_t kr = vm_region_recurse_64(task, &regionBase, &regionSize,
                                                    &depth, (vm_region_info_t)&info, &infoCnt);
            if (kr != KERN_SUCCESS) break;
            if (info.is_submap) { regionSize = 0; depth++; continue; }

            uint64_t rb = regionBase, rs = regionSize;
            if (rb >= range.end) break;
            if (rb + rs > range.end) rs = range.end - rb;

            // 提前过滤范围外区域（原版扫描后逐条判断，浪费大量 CPU）
            if (rb + rs <= range.start) continue;

            // 跳过自身线程栈区
            if (task == mach_task_self()) {
                size_t stackSize = pthread_get_stacksize_np(pthread_self());
                size_t stackAddr = (size_t)pthread_get_stackaddr_np(pthread_self());
                if ((stackAddr >= rb && stackAddr < rb + rs) ||
                    (stackAddr + stackSize > rb && stackAddr <= rb + rs)) continue;
            }

            if (!(info.protection & VM_PROT_WRITE)) continue;

            regions[rb] = rs;
            if (regionSize == 0) break; // 防御死循环
        }

        size_t i = 0;
        for (map<uint64_t,uint64_t>::iterator it = regions.begin(); it != regions.end(); ++it) {
            JJScanLog(@"handle region[%lu/%lu] %p %llx", (unsigned long)i++,
                      (unsigned long)regions.size(), it->first, it->second);
            ScanRegion(range, it->first, it->second, target, type);
            if (resultLimitHit) break;
        }
    }

    void ScanAgain(AddrRange range, const void* target, int type)
    {
        size_t newCount = 0;

        for (size_t i = 0; i < result->regions.size(); i++)
        {
            result_region* region = result->regions[i];
            if ((region->region_base + region->region_size) < range.start ||
                 region->region_base > range.end) {
                delete region;
                result->regions[i] = NULL;
                continue;
            }

            int len = JJ_Search_Type_Len[type];
            result_region* newRegion = NULL;
            RegionAccessor accessor(task);
            if (accessor.open(region->region_base, region->region_size)) {
                for (size_t j = 0; j < region->slides.size(); j++)
                {
                    uint32_t slide = region->slides[j];
                    uint64_t address = region->region_base + slide;
                    if (address < range.start || address >= range.end) continue;

                    size_t available = 0;
                    const uint8_t* p = accessor.data(slide, (size_t)len, &available);
                    if (!p || available < (size_t)len) continue;

                    if (JJMatch(p, type, target, float_tolerance)) {
                        if (!newRegion) newRegion = new result_region(region->region_base, region->region_size);
                        newRegion->slides.push_back(slide);
                        if (!region->types.empty() && j < region->types.size())
                            newRegion->types.push_back(region->types[j]);
                        newCount++;
                        if (newCount >= kJJMaxResults) { resultLimitHit = true; break; }
                    }
                }
            }

            delete region;
            result->regions[i] = newRegion;
            if (newRegion) newRegion->slides.shrink_to_fit();
            if (resultLimitHit) break;
        }

        result->regions.erase(remove(result->regions.begin(), result->regions.end(), (result_region*)NULL),
                              result->regions.end());
        result->regions.shrink_to_fit();
        result->count = newCount;
    }

public:
    JJMemoryEngine(mach_port_t t) : task(t), result(NULL), firstScanDone(false),
                                    float_tolerance(0.0f), lastNumberType(0),
                                    resultLimitHit(false), rangeMask(0), protStamp(0)
    {
        result = new Result;
        result->count = 0;
    }

    ~JJMemoryEngine() { freeResults(); }

    void SetFloatTolerance(float d) { std::lock_guard<std::recursive_mutex> lk(mtx); float_tolerance = d; }
    void SetRanges(uint64_t mask) { rangeMask = mask; }
    uint64_t GetRanges() const { return rangeMask; }
    bool isResultLimitHit() const { return resultLimitHit; }

    // 切换目标进程：不重建引擎对象（重建会让后台扫描持野指针 → 崩溃），
    // 只换 task port 并清空结果，整个过程在同一把锁里完成。
    void SetTask(mach_port_t t)
    {
        std::lock_guard<std::recursive_mutex> lk(mtx);
        task = t;
        clearResults();
    }

    // [v13] 对外暴露的最小面：精炼扫描 / 目标 task / 分配内存页
    //   对外提供精炼扫描入口，但不把
    //   ScanAgain / task 这些内部成员直接公开。
    void JJRefineMemory(AddrRange range, const void* target, int type)
    {
        ScanAgain(range, target, type);
    }
    mach_port_t TaskPort() const { return task; }

    void JJScanMemory(AddrRange range, const void* target, int type)
    {
        if (type <= 0 || type >= JJ_Search_Type_Max) return;
        std::lock_guard<std::recursive_mutex> lk(mtx);
        lastNumberType = type;
        resultLimitHit = false;

        if (firstScanDone) ScanAgain(range, target, type);
        else { FirstScan(range, target, type); firstScanDone = true; }
    }

    // =====================================================================
    // 字符串搜索（新增）：UTF-8 / UTF-16LE，可选大小写敏感
    //   结果类型统一记为 0，由上层 lastSearchType=@"STR" 决定格式化方式
    // =====================================================================
    bool MatchString(const uint8_t* p, const void* pat, size_t len, bool caseSensitive)
    {
        if (caseSensitive) return memcmp(p, pat, len) == 0;
        const uint8_t* a = p;
        const uint8_t* b = (const uint8_t*)pat;
        for (size_t i = 0; i < len; i++) {
            uint8_t ca = a[i], cb = b[i];
            if (ca >= 'A' && ca <= 'Z') ca = (uint8_t)(ca + 32);
            if (cb >= 'A' && cb <= 'Z') cb = (uint8_t)(cb + 32);
            if (ca != cb) return false;
        }
        return true;
    }

    // 统计单块缓冲内的字符串命中位置
    size_t ScanStringMatches(uint64_t buffer, size_t size, const void* pat, size_t len,
                             bool caseSensitive, vector<uint32_t>& out,
                             uint64_t regionBase, size_t limit)
    {
        if (len == 0 || size < len) return 0;
        size_t count = 0;
        const uint8_t* base = (const uint8_t*)buffer;
        const uint8_t* end = base + size - len;
        const uint8_t first = ((const uint8_t*)pat)[0];
        const uint8_t firstLower = (first >= 'A' && first <= 'Z') ? (uint8_t)(first + 32) : first;

        const uint8_t* p = base;
        while (p <= end) {
            // 首字节快速过滤，未命中直接跳过（大幅提速）
            if (caseSensitive) {
                const uint8_t* q = (const uint8_t*)memchr(p, first, (size_t)(end - p) + 1);
                if (!q) break;
                p = q;
            } else {
                const uint8_t* scan = p;
                while (scan <= end && *scan != first && *scan != firstLower) scan++;
                if (scan > end) break;
                p = scan;
            }
            if (MatchString(p, pat, len, caseSensitive)) {
                out.push_back((uint32_t)(p - base));   // 块内偏移，调用方叠加块起点
                if (++count >= limit) break;
            }
            p++;
        }
        return count;
    }

    void FirstScanString(AddrRange range, const void* pat, size_t len, bool caseSensitive)
    {
        vm_size_t regionSize = 0;
        vm_address_t regionBase = range.start;
        natural_t depth = 1;

        while (regionBase < range.end && regions.size() < kJJMaxRegions) {
            regionBase += regionSize;
            struct vm_region_submap_info_64 info = {0};
            mach_msg_type_number_t infoCnt = VM_REGION_SUBMAP_INFO_COUNT_64;
            kern_return_t kr = vm_region_recurse_64(task, &regionBase, &regionSize,
                                                    &depth, (vm_region_info_t)&info, &infoCnt);
            if (kr != KERN_SUCCESS) break;
            if (info.is_submap) { regionSize = 0; depth++; continue; }

            uint64_t rb = regionBase, rs = regionSize;
            if (rb >= range.end) break;
            if (rb + rs > range.end) rs = range.end - rb;
            if (rb + rs <= range.start) continue;
            if (!(info.protection & VM_PROT_WRITE)) continue;
            if (rs == 0) break;
            regions[rb] = rs;
        }

        for (map<uint64_t,uint64_t>::iterator it = regions.begin(); it != regions.end(); ++it) {
            if (resultLimitHit) break;
            RegionAccessor accessor(task);
            if (!accessor.open(it->first, it->second)) continue;

            result_region* newRegion = NULL;
            size_t pos = 0;
            vector<uint32_t> hits;          // 复用，避免每块反复分配
            hits.reserve(1024);
            while (pos + len <= it->second) {
                size_t available = 0;
                const uint8_t* p = accessor.data(pos, len, &available);
                if (!p) break;

                hits.clear();
                ScanStringMatches((uint64_t)p, available, pat, len, caseSensitive, hits, 0, 4096);
                if (!hits.empty()) {
                    if (!newRegion) newRegion = new result_region(it->first, (size_t)it->second);
                    for (size_t i = 0; i < hits.size(); i++) {
                        uint64_t address = it->first + pos + hits[i];
                        if (address < range.start || address + len > range.end) continue;
                        newRegion->slides.push_back((uint32_t)(pos + hits[i]));
                        result->count++;
                        if (result->count >= kJJMaxResults) { resultLimitHit = true; break; }
                    }
                    if (resultLimitHit) break;
                }
                // 推进：留 len-1 重叠，避免跨块漏匹配
                size_t step = available >= len ? available - len + 1 : 1;
                if (step == 0) step = 1;
                pos += step;
            }
            if (newRegion) { newRegion->slides.shrink_to_fit(); result->regions.push_back(newRegion); }
        }
    }

    void ScanAgainString(const void* pat, size_t len, bool caseSensitive)
    {
        size_t newCount = 0;
        for (size_t i = 0; i < result->regions.size(); i++) {
            result_region* region = result->regions[i];
            result_region* newRegion = NULL;
            RegionAccessor accessor(task);
            if (accessor.open(region->region_base, region->region_size)) {
                for (size_t j = 0; j < region->slides.size(); j++) {
                    uint32_t slide = region->slides[j];
                    size_t available = 0;
                    const uint8_t* p = accessor.data(slide, len, &available);
                    if (!p || available < len) continue;
                    if (MatchString(p, pat, len, caseSensitive)) {
                        if (!newRegion) newRegion = new result_region(region->region_base, region->region_size);
                        newRegion->slides.push_back(slide);
                        newCount++;
                        if (newCount >= kJJMaxResults) { resultLimitHit = true; break; }
                    }
                }
            }
            delete region;
            result->regions[i] = newRegion;
            if (newRegion) newRegion->slides.shrink_to_fit();
            if (resultLimitHit) break;
        }
        result->regions.erase(remove(result->regions.begin(), result->regions.end(), (result_region*)NULL),
                              result->regions.end());
        result->regions.shrink_to_fit();
        result->count = newCount;
    }

    // 对外：字符串搜索（auto refine）
    void JJScanString(AddrRange range, const void* pat, size_t len, bool caseSensitive)
    {
        if (!pat || len == 0) return;
        std::lock_guard<std::recursive_mutex> lk(mtx);
        lastNumberType = 0;
        resultLimitHit = false;
        if (firstScanDone) ScanAgainString(pat, len, caseSensitive);
        else { FirstScanString(range, pat, len, caseSensitive); firstScanDone = true; }
    }

    // 读取字符串结果（最多 maxLen 字节，遇 0 截止）
    size_t JJReadString(char* buf, uint64_t addr, size_t maxLen)
    {
        if (!buf || maxLen == 0) return 0;
        if (!readMemory(buf, addr, maxLen)) return 0;
        size_t n = 0;
        while (n < maxLen && buf[n] != 0) n++;
        return n;
    }

    // =====================================================================
    // 联合（分组）搜索：连续 N 个同类型值一次性匹配
    //   pattern 为 count*len 字节，按 type 对齐连续比较（浮点走容差）
    // =====================================================================
    void FirstScanGroup(AddrRange range, const void* pattern, int type, int count)
    {
        int len = JJ_Search_Type_Len[type];
        if (len <= 0 || count <= 0) return;
        size_t total = (size_t)len * (size_t)count;

        vm_size_t regionSize = 0;
        vm_address_t regionBase = range.start;
        natural_t depth = 1;
        while (regionBase < range.end && regions.size() < kJJMaxRegions) {
            regionBase += regionSize;
            struct vm_region_submap_info_64 info = {0};
            mach_msg_type_number_t infoCnt = VM_REGION_SUBMAP_INFO_COUNT_64;
            kern_return_t kr = vm_region_recurse_64(task, &regionBase, &regionSize,
                                                    &depth, (vm_region_info_t)&info, &infoCnt);
            if (kr != KERN_SUCCESS) break;
            if (info.is_submap) { regionSize = 0; depth++; continue; }
            uint64_t rb = regionBase, rs = regionSize;
            if (rb >= range.end) break;
            if (rb + rs > range.end) rs = range.end - rb;
            if (rb + rs <= range.start) continue;
            if (!(info.protection & VM_PROT_WRITE)) continue;
            if (rs == 0) break;
            regions[rb] = rs;
        }

        for (map<uint64_t,uint64_t>::iterator it = regions.begin(); it != regions.end(); ++it) {
            if (resultLimitHit) break;
            RegionAccessor accessor(task);
            if (!accessor.open(it->first, it->second)) continue;

            result_region* newRegion = NULL;
            size_t pos = 0;
            while (pos + total <= it->second) {
                size_t available = 0;
                const uint8_t* p = accessor.data(pos, total, &available);
                if (!p || available < total) break;

                uint64_t maxStart = available - total;
                uint64_t alignedEnd = maxStart / (uint64_t)len * (uint64_t)len;
                for (uint64_t off = 0; off <= alignedEnd; off += (uint64_t)len) {
                    const uint8_t* base = p + off;
                    bool ok = true;
                    for (int k = 0; k < count; k++) {
                        if (!JJMatch(base + (size_t)k * len, type,
                                     (const uint8_t*)pattern + (size_t)k * len, float_tolerance)) {
                            ok = false; break;
                        }
                    }
                    if (ok) {
                        if (!newRegion) newRegion = new result_region(it->first, (size_t)it->second);
                        newRegion->slides.push_back((uint32_t)(pos + off));
                        result->count++;
                        if (result->count >= kJJMaxResults) { resultLimitHit = true; break; }
                    }
                }
                if (resultLimitHit) break;
                size_t step = available >= total ? available - total + 1 : 1;
                if (step == 0) step = 1;
                pos += step;
            }
            if (newRegion) { newRegion->slides.shrink_to_fit(); result->regions.push_back(newRegion); }
        }
    }

    void ScanAgainGroup(const void* pattern, int type, int count)
    {
        int len = JJ_Search_Type_Len[type];
        if (len <= 0 || count <= 0) return;
        size_t total = (size_t)len * (size_t)count;
        size_t newCount = 0;

        for (size_t i = 0; i < result->regions.size(); i++) {
            result_region* region = result->regions[i];
            result_region* newRegion = NULL;
            RegionAccessor accessor(task);
            if (accessor.open(region->region_base, region->region_size)) {
                for (size_t j = 0; j < region->slides.size(); j++) {
                    uint32_t slide = region->slides[j];
                    size_t available = 0;
                    const uint8_t* p = accessor.data(slide, total, &available);
                    if (!p || available < total) continue;
                    bool ok = true;
                    for (int k = 0; k < count; k++) {
                        if (!JJMatch(p + (size_t)k * len, type,
                                     (const uint8_t*)pattern + (size_t)k * len, float_tolerance)) {
                            ok = false; break;
                        }
                    }
                    if (ok) {
                        if (!newRegion) newRegion = new result_region(region->region_base, region->region_size);
                        newRegion->slides.push_back(slide);
                        newCount++;
                        if (newCount >= kJJMaxResults) { resultLimitHit = true; break; }
                    }
                }
            }
            delete region;
            result->regions[i] = newRegion;
            if (newRegion) newRegion->slides.shrink_to_fit();
            if (resultLimitHit) break;
        }
        result->regions.erase(remove(result->regions.begin(), result->regions.end(), (result_region*)NULL),
                              result->regions.end());
        result->regions.shrink_to_fit();
        result->count = newCount;
    }

    void JJScanGroup(AddrRange range, const void* pattern, int type, int count)
    {
        if (type <= 0 || type >= JJ_Search_Type_Max || count <= 0) return;
        std::lock_guard<std::recursive_mutex> lk(mtx);
        lastNumberType = type;
        resultLimitHit = false;
        if (firstScanDone) ScanAgainGroup(pattern, type, count);
        else { FirstScanGroup(range, pattern, type, count); firstScanDone = true; }
    }

    // =====================================================================
    // 邻近搜索（Nearby / 附近筛选）—— 按上游 H5GG/H5GG MemScan.h 的逻辑还原
    //
    //  上游原版 (https://github.com/H5GG/H5GG MemScan.h::JJNearBySearch):
    //   1) win = range - range%len + len；对每个旧地址 s 扫描 [s-win, s+win)；
    //   2) 同一 region 内相邻旧地址的窗口用 lastpos 合并，重叠部分只扫一次；
    //   3) 每个窗口记录第一个命中 foundfirst 与最后一个命中 foundlast；
    //   4) 旧结果从 lastold 开始检查：落在 (first-win, first+win) 或
    //      (last-win, last+win) 内的旧地址合并保留（保留自身类型；types 为空时
    //      用上次扫描类型 lastNumberType）；
    //   5) 命中地址类型 = 本次 type；无命中的 region 丢弃。
    //
    //  与上游的刻意差异（都是修复，不是偏差）：
    //   · 0 命中回滚旧结果并返回 0（上游直接清空结果，用户无法换类型重试）；
    //   · 命中地址与旧地址同址时保留「新命中类型」（上游旧循环会覆盖成旧类型）；
    //   · 结果集上限保护 kJJMaxResults（上游无上限）。
    //  说明：旧实现（v0.0.1 早期）把合并写成「边遍历边 push_back」造成连锁扩散，
    //  且旧地址统一标成新类型、窗口左侧少 len —— 均已按上游逻辑修正。
    // =====================================================================
    int JJNearBySearch(size_t range, const void* target, int type)
    {
        if (type <= 0 || type >= JJ_Search_Type_Max) return -1;
        std::lock_guard<std::recursive_mutex> lk(mtx);

        const int len = JJ_Search_Type_Len[type];
        if (len <= 0) return -1;

        resultLimitHit = false;
        // -1 = 当前没有可收窄的结果集（列表为空），调用方据此提示"请先搜索"
        if (!result || result->count == 0) return -1;

        // 与上游一致：range -= range%len; range += len;
        size_t win = range;
        win -= win % (size_t)len;
        win += (size_t)len;
        if (win < (size_t)len) win = (size_t)len;

        // 旧结果类型：首扫不记录 types 时，上游用 lastNumberType 回退
        const int prevType = this->lastNumberType;

        Result* old = result;
        Result* next = new Result;      // 候选结果：确认有命中之后才顶上
        next->count = 0;

        size_t newCount = 0;

        auto dropRegion = [](result_region* r) {
            if (!r) return;
            vector<uint32_t>().swap(r->slides);
            vector<int8_t>().swap(r->types);
            delete r;
        };

        for (size_t i = 0; i < old->regions.size(); i++) {
            result_region* region = old->regions[i];
            if (!region) continue;
            if (resultLimitHit || newCount >= kJJMaxResults) { resultLimitHit = true; break; }
            if (region->slides.empty()) continue;

            const uint64_t rbase = region->region_base;
            const uint64_t rsize = region->region_size;
            const bool hasType = !region->types.empty();

            // 旧地址按偏移升序并附带各自类型
            vector<pair<uint32_t, int8_t> > olds;
            olds.reserve(region->slides.size());
            for (size_t k = 0; k < region->slides.size(); k++) {
                int8_t t = (hasType && k < region->types.size() && region->types[k] > 0)
                           ? region->types[k]
                           : (int8_t)(prevType > 0 ? prevType : type);
                olds.push_back(make_pair(region->slides[k], t));
            }
            sort(olds.begin(), olds.end(),
                 [](const pair<uint32_t, int8_t>& a, const pair<uint32_t, int8_t>& b) {
                     return a.first < b.first;
                 });

            RegionAccessor accessor(task);
            if (!accessor.open(rbase, rsize)) continue;

            // 与上游一致的窗口扫描顺序 / lastold / lastpos / matched(map 去重+排序)
            std::map<uint32_t, int8_t> regionMerged;
            size_t lastold = 0;
            int64_t lastpos = 0;

            for (size_t j = 0; j < olds.size(); j++) {
                const uint32_t curslide = olds[j].first;
                int64_t rs = (int64_t)curslide - (int64_t)win;
                int64_t re = (int64_t)curslide + (int64_t)win;
                if (rs < 0) rs = 0;
                if (re > (int64_t)rsize) re = (int64_t)rsize;
                if (lastpos > rs) rs = lastpos;
                if (re > lastpos) lastpos = re;
                if (rs >= re) continue;

                uint32_t foundfirst = 0, foundlast = 0;
                size_t foundcount = 0;

                // 注意：上游不把窗口起点对齐到 len（只对对齐后的正常结果等价，
                // loadResults 等非对齐地址必须保持同样的扫描格点）
                uint64_t pos = (uint64_t)rs;
                const uint64_t end = (uint64_t)re;
                while (pos + (uint64_t)len <= end) {
                    size_t available = 0;
                    const uint8_t* p = accessor.data((uint64_t)pos, (size_t)len, &available);
                    if (!p) break;
                    size_t usable = (size_t)min((uint64_t)available, end - pos);
                    if (usable < (size_t)len) break;

                    vector<uint32_t> hits;
                    ScanMatches((uint64_t)p, usable, target, type, hits,
                                pos, kJJMaxResults - newCount);
                    for (size_t k = 0; k < hits.size(); k++) {
                        uint32_t h = hits[k];
                        regionMerged[h] = (int8_t)type;
                        if (foundcount == 0) foundfirst = h;
                        foundlast = h;
                        foundcount++;
                    }
                    uint64_t step = usable - (usable % (uint64_t)len);
                    pos += step > 0 ? step : (uint64_t)len;
                    if (foundcount >= kJJMaxResults) break;
                }

                if (foundcount) {
                    // 上游条件：旧地址落在 (first-win, first+win) 或 (last-win, last+win)
                    const int64_t fdown = (int64_t)foundfirst - (int64_t)win;
                    const int64_t fup   = (int64_t)foundfirst + (int64_t)win;
                    const int64_t ldown = (int64_t)foundlast - (int64_t)win;
                    const int64_t lup   = (int64_t)foundlast + (int64_t)win;
                    for (size_t o = lastold; o < olds.size(); o++) {
                        int64_t oldslide = (int64_t)olds[o].first;
                        if ((oldslide > fdown && oldslide < fup) ||
                            (oldslide > ldown && oldslide < lup)) {
                            // 同址命中保留新类型（上游会覆盖成旧类型）
                            if (regionMerged.find(olds[o].first) == regionMerged.end())
                                regionMerged[olds[o].first] = olds[o].second;
                            lastold = o + 1;
                        }
                    }
                }
                if (regionMerged.size() >= kJJMaxResults) { resultLimitHit = true; break; }
            }

            if (!regionMerged.empty()) {
                result_region* nr = new result_region(rbase, rsize);
                size_t room = kJJMaxResults > newCount ? (kJJMaxResults - newCount) : 0;
                size_t taken = 0;
                for (std::map<uint32_t, int8_t>::iterator it = regionMerged.begin();
                     it != regionMerged.end(); ++it) {
                    if (taken >= room) { resultLimitHit = true; break; }
                    nr->slides.push_back(it->first);
                    nr->types.push_back(it->second);
                    taken++;
                }
                if (taken) {
                    nr->slides.shrink_to_fit();
                    nr->types.shrink_to_fit();
                    newCount += taken;
                    next->regions.push_back(nr);
                } else {
                    delete nr;
                }
            }
            if (resultLimitHit || newCount >= kJJMaxResults) { resultLimitHit = true; break; }
        }

        if (newCount == 0) {
            // 0 命中：丢弃本轮候选，原结果集原封不动（上游会清空，此处刻意保留）
            for (size_t i = 0; i < next->regions.size(); i++) dropRegion(next->regions[i]);
            vector<result_region*>().swap(next->regions);
            delete next;
            return 0;
        }

        // 收窄成功：此刻才释放旧结果集，并切换到新结果
        for (size_t i = 0; i < old->regions.size(); i++) dropRegion(old->regions[i]);
        vector<result_region*>().swap(old->regions);
        delete old;

        next->count = newCount;
        next->regions.shrink_to_fit();
        result = next;
        // 与上游一致：不修改 lastNumberType（当前结果类型由 types 数组记录）
        return (int)newCount;
    }

    bool JJReadMemory(void* buf, uint64_t addr, int type)
    {
        if (type <= 0 || type >= JJ_Search_Type_Max) return false;
        return readMemory(buf, addr, (size_t)JJ_Search_Type_Len[type]);
    }

    // 原始字节读取：内存查看 / Hex dump / 指针链解析使用
    bool JJReadBlock(void* buf, uint64_t addr, size_t len)
    {
        if (!buf || !len || len > 4096) return false;
        return readMemory(buf, addr, len);
    }

    // 批量读取：一次遍历完成
    bool JJReadValues(void* outBuf, const uint64_t* addrs, const int* types, size_t count, size_t stride)
    {
        for (size_t i = 0; i < count; i++) {
            int type = types[i];
            if (type <= 0 || type >= JJ_Search_Type_Max) return false;
            if (!readMemory((uint8_t*)outBuf + i * stride, addrs[i], (size_t)JJ_Search_Type_Len[type]))
                return false;
        }
        return true;
    }

    bool JJWriteMemory(void* address, const void* target, int type)
    {
        if (type <= 0 || type >= JJ_Search_Type_Max) return false;
        std::lock_guard<std::recursive_mutex> lk(mtx);
        size_t len = (size_t)JJ_Search_Type_Len[type];
        uint64_t addr = (uint64_t)address;

        bool cached = false;
        vm_prot_t protection = cachedProtection(addr, &cached);
        bool protectChanged = false;
        uint64_t pageBase = addr & ~((uint64_t)PAGE_MASK);

        if (!cached) {
            mach_port_t object_name;
            mach_vm_size_t regionSize = 0;
            mach_vm_address_t regionBase = addr;
            vm_region_basic_info_data_64_t info = {0};
            mach_msg_type_number_t infoCnt = VM_REGION_BASIC_INFO_COUNT_64;
            kern_return_t kr = mach_vm_region(task, &regionBase, &regionSize,
                                              VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info,
                                              &infoCnt, &object_name);
            if (kr != KERN_SUCCESS) return false;
            protection = info.protection;
            cacheProtection(addr, protection);
        }

        if (!(protection & VM_PROT_WRITE)) {
            kern_return_t kr = mach_vm_protect(task, pageBase, (mach_vm_size_t)PAGE_SIZE, false,
                                               protection | VM_PROT_WRITE | VM_PROT_COPY);
            if (kr != KERN_SUCCESS)
                kr = mach_vm_protect(task, pageBase, (mach_vm_size_t)PAGE_SIZE, false,
                                     VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY);
            if (kr != KERN_SUCCESS) return false;
            protectChanged = true;
            cacheProtection(addr, protection | VM_PROT_WRITE | VM_PROT_COPY);
        }

        bool ok = writeMemory((void*)addr, target, len);
        if (!ok && protectChanged) {
            mach_vm_protect(task, pageBase, (mach_vm_size_t)PAGE_SIZE, false,
                            VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY);
            ok = writeMemory((void*)addr, target, len);
        }

        if (protectChanged) {
            mach_vm_protect(task, pageBase, (mach_vm_size_t)PAGE_SIZE, false, protection);
            invalidateProtection(addr);
            cacheProtection(addr, protection);
        }
        return ok;
    }

    // 批量写入
    int JJWriteValues(const void* values, const uint64_t* addrs, const int* types, size_t count, size_t stride)
    {
        int ok = 0;
        for (size_t i = 0; i < count; i++) {
            if (JJWriteMemory((void*)addrs[i], (const uint8_t*)values + i * stride, types[i])) ok++;
        }
        return ok;
    }

    int JJWriteAll(const void* target, int type)
    {
        if (type <= 0 || type >= JJ_Search_Type_Max) return 0;
        std::lock_guard<std::recursive_mutex> lk(mtx);
        size_t len = (size_t)JJ_Search_Type_Len[type];
        int count = 0;
        for (size_t i = 0; i < result->regions.size(); i++) {
            result_region* region = result->regions[i];
            for (size_t j = 0; j < region->slides.size(); j++) {
                uint64_t address = region->region_base + region->slides[j];
                if (writeMemory((void*)address, target, len)) count++;
            }
        }
        return count;
    }

    size_t getResultsCount() const
    {
        std::lock_guard<std::recursive_mutex> lk(mtx);
        return result ? result->count : 0;
    }

    vector<void*> getResults(size_t count, size_t skip = 0)
    {
        std::lock_guard<std::recursive_mutex> lk(mtx);
        vector<void*> out;
        if (count == 0) return out;
        out.reserve(min(count, result->count));
        size_t index = 0;
        for (size_t i = 0; i < result->regions.size(); i++) {
            result_region* region = result->regions[i];
            if (index + region->slides.size() <= skip) { index += region->slides.size(); continue; }
            for (size_t j = 0; j < region->slides.size(); j++) {
                if (index >= skip && index - skip < count)
                    out.push_back((void*)(region->region_base + region->slides[j]));
                index++;
            }
            if (out.size() >= count) break;
        }
        return out;
    }

    // 优化版：返回连续 vector，无红黑树节点分配
    vector<JJResultItem> getResultsVector(int count, int skip = 0)
    {
        std::lock_guard<std::recursive_mutex> lk(mtx);
        vector<JJResultItem> out;
        if (count <= 0) return out;
        out.reserve((size_t)min((size_t)count, result->count));
        int index = 0;
        for (size_t i = 0; i < result->regions.size(); i++) {
            result_region* region = result->regions[i];
            if ((size_t)(index + region->slides.size()) <= (size_t)skip) {
                index += (int)region->slides.size();
                continue;
            }
            for (size_t j = 0; j < region->slides.size(); j++) {
                if (index >= skip && index - skip < count) {
                    int8_t t = (!region->types.empty() && j < region->types.size()) ? region->types[j] : 0;
                    out.push_back(JJResultItem((void*)(region->region_base + region->slides[j]), t));
                }
                index++;
            }
            if ((int)out.size() >= count) break;
        }
        return out;
    }

    // 兼容旧接口名，但返回类型升级为 vector（调用方需同步修改）
    vector<JJResultItem> getResultsAndTypes(int count, int skip = 0) { return getResultsVector(count, skip); }

    void getResultAt(size_t index, void** address, int8_t* type)
    {
        std::lock_guard<std::recursive_mutex> lk(mtx);
        *address = NULL; *type = 0;
        size_t i = 0;
        for (size_t r = 0; r < result->regions.size(); r++) {
            result_region* region = result->regions[r];
            if (i + region->slides.size() <= index) { i += region->slides.size(); continue; }
            size_t j = index - i;
            *address = (void*)(region->region_base + region->slides[j]);
            *type = (!region->types.empty() && j < region->types.size()) ? region->types[j] : 0;
            return;
        }
    }

    // [v13] 用地址集合替换当前结果集：
    //   结果集编辑（写入/批量修改）都走这里。
    // 性能：地址先排序，再按 region 归组，避免逐条 mach_vm_region（10 万条能省 99% 系统调用）。
    void JJSetResults(const uint64_t* addrs, const int* types, size_t count)
    {
        std::lock_guard<std::recursive_mutex> lk(mtx);
        freeResults();
        result = new Result;
        result->count = 0;
        if (!addrs || !count) return;

        vector<size_t> order(count);
        for (size_t i = 0; i < count; i++) order[i] = i;
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return addrs[a] < addrs[b]; });

        struct SlideType { uint32_t s; int8_t t; };
        vector<SlideType> bucket;
        uint64_t curBase = 0, curSize = 0;
        bool haveRegion = false;

        auto flush = [&]() {
            if (bucket.empty()) return;
            std::sort(bucket.begin(), bucket.end(),
                      [](const SlideType& a, const SlideType& b) { return a.s < b.s; });
            result_region* r = new result_region(curBase, curSize);
            for (size_t i = 0; i < bucket.size(); i++) {
                if (i && bucket[i].s == bucket[i - 1].s) continue;   // 去重
                r->slides.push_back(bucket[i].s);
                r->types.push_back(bucket[i].t);
            }
            r->slides.shrink_to_fit();
            r->types.shrink_to_fit();
            result->count += r->slides.size();
            if (r->slides.empty()) { delete r; }
            else result->regions.push_back(r);
            bucket.clear();
        };

        for (size_t k = 0; k < count; k++) {
            size_t src = order[k];
            uint64_t a = addrs[src];
            if (!a) continue;
            if (!haveRegion || a < curBase || a >= curBase + curSize) {
                flush();
                mach_vm_address_t region = (mach_vm_address_t)a;
                mach_vm_size_t size = 0;
                vm_region_basic_info_data_64_t info; memset(&info, 0, sizeof(info));
                mach_msg_type_number_t icount = VM_REGION_BASIC_INFO_COUNT_64;
                mach_port_t object = 0;
                if (mach_vm_region(task, &region, &size, VM_REGION_BASIC_INFO_64,
                                   (vm_region_info_t)&info, &icount, &object) != KERN_SUCCESS || !size ||
                    a < region || a >= region + size) {
                    haveRegion = false;
                    continue;
                }
                curBase = region; curSize = size; haveRegion = true;
            }
            SlideType st;
            st.s = (uint32_t)(a - curBase);
            st.t = (int8_t)(types ? types[src] : JJ_Search_Type_SInt);
            bucket.push_back(st);
        }
        flush();
    }

    void clearResults()
    {
        std::lock_guard<std::recursive_mutex> lk(mtx);
        freeResults();
        result = new Result;
        result->count = 0;
        regions.clear();
        firstScanDone = false;
        resultLimitHit = false;
        protCache.clear();
    }
};

// ===========================================================================
// 指针链反向搜索（Pointer Chain / Pointer Scan）
//
//  原理：目标地址 T 一定被某个 8 字节指针 P 指向（P + offset == T）；
//  P 本身又存在于某块可写内存里，如此向上回溯，直到指针落在模块的
//  静态数据段（模块基址 + 固定偏移）——这就是"基址链"。
//
//  性能：每层只扫描一遍可写内存（8 字节对齐），用 64 字节桶哈希把
//  "值 → 候选目标"的匹配降到 O(1)，避免 O(n·m) 双重循环。
// ===========================================================================
struct JJPointerHit {
    uint64_t where;        // 指针所在的地址
    uint64_t value;        // 指针的值
    uint32_t targetIndex;  // 命中的目标序号
    int64_t  offset;       // target - value
};

class JJPointerScanner
{
public:
    mach_port_t task;
    JJPointerScanner(mach_port_t t) : task(t) {}

    void collectRegions(AddrRange range, vector<pair<uint64_t,uint64_t> >& out, bool writableOnly)
    {
        out.clear();
        vm_size_t regionSize = 0;
        vm_address_t regionBase = range.start;
        natural_t depth = 1;
        while (regionBase < range.end && out.size() < (size_t)kJJMaxRegions) {
            regionBase += regionSize;
            struct vm_region_submap_info_64 info = {0};
            mach_msg_type_number_t infoCnt = VM_REGION_SUBMAP_INFO_COUNT_64;
            kern_return_t kr = vm_region_recurse_64(task, &regionBase, &regionSize, &depth,
                                                    (vm_region_info_t)&info, &infoCnt);
            if (kr != KERN_SUCCESS) break;
            if (info.is_submap) { regionSize = 0; depth++; continue; }
            uint64_t rb = regionBase, rs = regionSize;
            if (rb >= range.end) break;
            if (rb + rs > range.end) rs = range.end - rb;
            if (rb + rs <= range.start) continue;
            if (writableOnly && !(info.protection & VM_PROT_WRITE)) continue;
            if (rs < 8) continue;
            out.push_back(make_pair(rb, rs));
            if (regionSize == 0) break;
        }
    }

    // 单层扫描：在 regions 中寻找指向 targets 附近（0..maxOffset）的指针
    size_t scan(const vector<uint64_t>& targets,
                int64_t maxOffset,
                vector<JJPointerHit>& out,
                size_t maxTotal,
                const vector<pair<uint64_t,uint64_t> >& regions,
                volatile int* cancelFlag)
    {
        if (targets.empty() || maxOffset < 0) return 0;
        out.clear();

        // 64 字节桶：把每个目标登记到其 [t-maxOffset, t] 覆盖的所有桶
        unordered_map<uint64_t, vector<uint32_t> > buckets;
        for (uint32_t i = 0; i < (uint32_t)targets.size(); i++) {
            uint64_t t = targets[i];
            uint64_t lo = (t > (uint64_t)maxOffset) ? t - (uint64_t)maxOffset : 0;
            uint64_t b0 = lo >> 6, b1 = t >> 6;
            if (b1 - b0 > 4096) continue;   // 防御异常大的偏移范围
            for (uint64_t b = b0; b <= b1; b++) buckets[b].push_back(i);
        }

        for (size_t ri = 0; ri < regions.size(); ri++) {
            if (cancelFlag && *cancelFlag) break;
            uint64_t base = regions[ri].first, size = regions[ri].second;
            RegionAccessor accessor(task);
            if (!accessor.open(base, size)) continue;
            uint64_t pos = 0;
            while (pos + 8 <= size) {
                if (cancelFlag && *cancelFlag) break;
                size_t available = 0;
                const uint8_t* p = accessor.data((size_t)pos, 8, &available);
                if (!p || available < 8) break;
                size_t words = available / 8;
                for (size_t w = 0; w < words; w++) {
                    uint64_t v = 0;
                    memcpy(&v, p + w * 8, 8);
                    if (v < 0x1000) continue;
                    unordered_map<uint64_t, vector<uint32_t> >::iterator it = buckets.find(v >> 6);
                    if (it == buckets.end()) continue;
                    for (size_t k = 0; k < it->second.size(); k++) {
                        uint32_t ti = it->second[k];
                        uint64_t t = targets[ti];
                        if (t >= v && (t - v) <= (uint64_t)maxOffset) {
                            JJPointerHit h;
                            h.where = base + pos + w * 8;
                            h.value = v;
                            h.targetIndex = ti;
                            h.offset = (int64_t)(t - v);
                            out.push_back(h);
                            if (out.size() >= maxTotal) return out.size();
                        }
                    }
                }
                pos += (uint64_t)words * 8;
            }
        }
        return out.size();
    }
};

#endif /* JJ_Header_h */
