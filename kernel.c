//
// 2026/11/28.
//
#include "log.h"
#include "mimstring.h"

#define SUCCESSFUL 0
#define ERROR 1
#define PAGE_SIZE 4096ULL
//  Microsoft x64 ABI
typedef unsigned long long EFI_STATUS;

typedef struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL
EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;

typedef EFI_STATUS (*EFI_TEXT_STRING)(
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,
    CHAR16 *String
);

// typedef struct {
//     EFI_TABLE_HEADER                  Hdr;              // 0x00 (24)
//     CHAR16                           *FirmwareVendor;   // 0x18
//     UINT32                            FirmwareRevision;   // 0x20
//     UINT32                            _pad0;              // 0x24 显式补齐
//     EFI_HANDLE                        ConsoleInHandle;  // 0x28
//     void                             *ConIn;            // 0x30
//     EFI_HANDLE                        ConsoleOutHandle; // 0x38
//     EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *ConOut;           // 0x40  <-- 与 [r8+0x40] 对应
//     EFI_HANDLE                        StandardErrorHandle;
//     void                             *StdErr;
//     void                             *RuntimeServices;
//     void                             *BootServices;
//     UINTN                             NumberOfTableEntries;
//     void                             *ConfigurationTable;
// } EFI_SYSTEM_TABLE;

//
// typedef struct {
//     EFI_TABLE_HEADER                  Hdr;
//
//     CHAR16                            *FirmwareVendor;
//     UINT32                            FirmwareRevision;
//
//     EFI_HANDLE                        ConsoleInHandle;
//     EFI_SIMPLE_TEXT_INPUT_PROTOCOL    *ConIn;
//
//     EFI_HANDLE                        ConsoleOutHandle;
//     EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL   *ConOut;
//
//     EFI_HANDLE                        StandardErrorHandle;
//     EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL   *StdErr;
//
//     EFI_RUNTIME_SERVICES              *RuntimeServices;
//     EFI_BOOT_SERVICES                 *BootServices;
//
//     UINTN                             NumberOfTableEntries;
//     EFI_CONFIGURATION_TABLE           *ConfigurationTable;
//
// } EFI_SYSTEM_TABLE;
typedef UINT64 EFI_PHYSICAL_ADDRESS;
typedef UINT64 EFI_VIRTUAL_ADDRESS;

typedef struct {
    UINT32 Type; /* 0x00 */
    UINT32 Pad; /* 0x04 */
    EFI_PHYSICAL_ADDRESS PhysicalStart; /* 0x08 */
    EFI_VIRTUAL_ADDRESS VirtualStart; /* 0x10 */
    UINT64 NumberOfPages; /* 0x18 */
    UINT64 Attribute; /* 0x20 */
} EFI_MEMORY_DESCRIPTOR; /* sizeof = 0x28 = 40 */

typedef struct {
    void *buffer_address;
    UINTN size;
    UINTN map_key;
    UINTN descriptor_size;
    UINT32 descriptor_version;
    UINTN total_pages;
    // Image
    UINTN image_base;
    UINTN image_size;
} BOOT_INFO;

typedef EFI_STATUS (*EFI_GET_MEMORY_MAP)(
    UINTN *MemoryMapSize,
    EFI_MEMORY_DESCRIPTOR *MemoryMap,
    UINTN *MapKey,
    UINTN *DescriptorSize,
    UINT32 *DescriptorVersion
);

typedef EFI_STATUS (*EXIT_BOOT_SERVICES)(
    void *image_handle,
    UINTN map_key
);

typedef EFI_STATUS (*EFI_ALLOCATE_POOL)(
    UINT8 PoolType,
    UINTN Size,
    void **Buffer
);

typedef EFI_STATUS (*EFI_FREE_POOL)(
    void *Buffer
);

typedef struct {
    UINTN descriptor_size;
    // descriptors point
    EFI_MEMORY_DESCRIPTOR *memory_map;
    UINTN descriptor_page_offset;
    UINTN map_indexs_cursor;
    UINTN map_idexs_len;
    // index flexibility array point
    UINTN map_idxs[];
} M_DESCRIPTOR_;

static M_DESCRIPTOR_ *m_descriptor = NULL;
#define ALLOCATE_FAILURE 1
#define ALLOCATE_MAX_LIMIT 2


// 问题: 哪个物理页归我使用？
int AllocatePage(void *ret) {
    // m_descriptor->descriptor_size:0x0000000000000030
    // m_descriptor->descriptor_page_offset:0x0000000000000000
    // m_descriptor->map_idexs_len:0x0000000000000007
    // m_descriptor->map_idexs:
    // 0x0000000000000001
    // 0x0000000000000002
    // 0x0000000000000004
    // 0x0000000000000006
    // 0x0000000000000009
    // 0x000000000000000B
    // 0x0000000000000072
    if (m_descriptor == NULL || ret == NULL || m_descriptor->map_idexs_len == 0) return ALLOCATE_FAILURE; // Empty
    const UINTN descriptor_size = m_descriptor->descriptor_size;
    const UINTN map_indexs_len = m_descriptor->map_idexs_len;

    for (UINTN i = m_descriptor->map_indexs_cursor; i < map_indexs_len; i++) {
        const UINTN descriptor_index = *(m_descriptor->map_idxs + i);
        const EFI_MEMORY_DESCRIPTOR *descriptor = (EFI_MEMORY_DESCRIPTOR *) (
            (UINT8 *) m_descriptor->memory_map + descriptor_index * descriptor_size); // adder offset
        const UINTN numberOfPages = descriptor->NumberOfPages;
        // 还在当前descriptor offset 从 0 开始
        if (m_descriptor->descriptor_page_offset < numberOfPages) {
            *(UINT64 *) ret = descriptor->PhysicalStart + m_descriptor->descriptor_page_offset * PAGE_SIZE;
            // toUpdate of successful
            m_descriptor->descriptor_page_offset++;
            m_descriptor->map_indexs_cursor = i;

            SimplePrint2Log(
                "[ALLOC] Start=%016llX Offset=%llu PA=%016llX\r\n",
                descriptor->PhysicalStart,
                m_descriptor->descriptor_page_offset,
                *(UINT64 *) ret
            );
            return SUCCESSFUL;
        }
        if (i == map_indexs_len - 1) {
            m_descriptor->map_indexs_cursor = i;
            return ALLOCATE_MAX_LIMIT;
        }
        m_descriptor->descriptor_page_offset = 0; // reset 0
    }
    return ALLOCATE_FAILURE;
}


//------------------------Virtual address Mapping----------------------------//
// problem 1 : How many Virtual Address ?
// 以48位虚拟地址为例, 低 12 为 offset (页内)
// 那么存在 2^{36}(total count) * 8 byte(size) = 512 GiB
// 如果我们使用 512Gb 的内存数组大小 可以储存所有可能的虚拟地址(单位是 page)
// index(Virtual address) -> value(Physical address) -> 时间复杂度是: O1
// 这种内存消耗是不可实现的

// solving ideas:
// 因为 total count 是 2^{36}
// 那么 page -> 4096 -> 8 * 512
// 也就是说 4 个 page 的笛卡尔组合是 512^{4} * 8 = 2^{36}  * 8= 512 GiB
// 我们需要把 Virtual Address 拆成 4个 index (组合唯一)

// Like :
//  V -> [table A](A index) -> [table B](B index) -> [table C](C index) -> [table D](D index) -> P
// 位范围	63–48	47–39	38–30	29–21    20–12	  11–0
// 位数	   16 位	 9b	    9b      9b	     9b	      12b
// 含义	  重复第47位    Aindex  Bindex  Cindex  Dindex	  PageOffset
// 9b = 9bit = 2^{9}

//--------------------------------------------------------------------------//
#define TABLE_STEP 8
#define PERMISSION_MASK_RW  0x0000000000000003ULL

static UINTN PML4PhysicalStartAddressRootTable = 0;

typedef struct {
    unsigned int PML4Index;
    unsigned int PDPTIndex;
    unsigned int PDIndex;
    unsigned int DIndex;
    unsigned int PageOffset;
} VIRTUAL_ADDRESS_PARSER;


int VirtualAddressParser(const UINTN va, VIRTUAL_ADDRESS_PARSER *vap) {
    //  V -> [table A](A index) -> [table B](B index) -> [table C](C index) -> [table D](D index) -> P
    // 位范围	63–48	47–39	38–30	29–21    20–12	  11–0
    // 位数	   16 位	 9b	    9b      9b	     9b	      12b
    // 含义	  重复第47位  Aindex  Bindex  Cindex  Dindex	  PageOffset
    if (vap == NULL) return 1;
    vap->PML4Index = va >> 39 & 0x00000000000001FFULL;
    vap->PDPTIndex = va >> 30 & 0x00000000000001FFULL;
    vap->PDIndex = va >> 21 & 0x00000000000001FFULL;
    vap->DIndex = va >> 12 & 0x00000000000001FFULL;
    vap->PageOffset = va & 0x0000000000000FFFULL;
    return 0;
}

#define VA_NO_MAPPING 1
#define VA_NO_MAPPING_ROOT_TABLE 2
#define VA_RECURSION_MAX_ARRAY_COUNT 3

int VirtualAddressMappingPhysical(const UINTN va, UINTN *pa) {
    if (!PML4PhysicalStartAddressRootTable)
        return VA_NO_MAPPING_ROOT_TABLE;
    VIRTUAL_ADDRESS_PARSER vpa = {0};
    VirtualAddressParser(va, &vpa);
    const UINTN pdpt_address = *(UINTN *) (PML4PhysicalStartAddressRootTable + vpa.PML4Index * TABLE_STEP);
    if ((pdpt_address & 1ULL) == 0) return VA_NO_MAPPING;
    const UINTN pdptBase = pdpt_address & ~0xFFFULL;

    const UINTN pd_address = *(UINTN *) (pdptBase + vpa.PDPTIndex * TABLE_STEP);
    if ((pd_address & 1ULL) == 0) return VA_NO_MAPPING;
    const UINTN pdBase = pd_address & ~0xFFFULL;

    const UINTN d_address = *(UINTN *) (pdBase + vpa.PDIndex * TABLE_STEP);
    if ((d_address & 1ULL) == 0) return VA_NO_MAPPING;
    const UINTN dBase = d_address & ~0xFFFULL;

    UINTN p = *(UINTN *) (dBase + vpa.DIndex * TABLE_STEP);
    if ((p & 1ULL) == 0) return VA_NO_MAPPING;
    p = p & ~0xFFFULL;
    *pa = p + vpa.PageOffset;
    return SUCCESSFUL;
}

// VirtualAddressCreatePhysical 是一个递归函数(或者说是递归思想)
// 例如-> 0x1000 -> 0x1000
// PML4[0](储存着 PDPT[0] 地址 0x2000) -> PDPT[0](储存着 PD[0] 地址 0x3000) -> PD[0](储存着 D[0] 地址 0x4000) -> D[1]
// 那么 0x2000 是不是也是一个未映射的地址 ?
// 是的
// 0x2000 也需要 VirtualAddressCreatePhysical
// 这就是典型的 VirtualAddressCreatePhysical 内部实现中 也存在条件情况 调用自身(VirtualAddressCreatePhysical)

// va : VirtualAddress
// pa : PyhsicalAddress
// res_address (Array): Recursion Create Address
// 问题: 我还希望通过哪个虚拟地址访问这个物理页？
int VirtualAddressCreatePhysical(const UINTN va, const UINTN pa, UINTN rs_array[], UINTN *current_idx,
                                 const UINTN len) {
    if (!PML4PhysicalStartAddressRootTable) {
        return VA_NO_MAPPING_ROOT_TABLE;
    }
    VIRTUAL_ADDRESS_PARSER vpa = {0};
    VirtualAddressParser(va, &vpa);
    int status = SUCCESSFUL;

    UINTN pdpt_entry = *(UINTN *) (PML4PhysicalStartAddressRootTable + vpa.PML4Index * TABLE_STEP);
    UINTN pdpt_base = pdpt_entry & ~0xFFFULL;
    if ((pdpt_entry & 1ULL) == 0) {
        UINTN pdpt_new_address = 0;
        // create new table
        status = AllocatePage(&pdpt_new_address);
        if (status) {
            SimplePrint2Log("[ERROR] [ALLOC] PDPT va=%016llX status=%hhd \r\n", va, status);
            return status;
        }
        memset((void *) pdpt_new_address, 0, PAGE_SIZE);
        *(UINTN *) (PML4PhysicalStartAddressRootTable + vpa.PML4Index * TABLE_STEP) =
                pdpt_new_address | PERMISSION_MASK_RW;
        SimplePrint2Log("[INFO]  [TABLE] link PDPT va=%016llX, pdpt_new_address=%llu \r\n", va, pdpt_new_address);
        status = VirtualAddressCreatePhysical(pdpt_new_address, pdpt_new_address, rs_array, current_idx, len);
        if (status) {
            SimplePrint2Log("[ERROR] [TABLE] map PDPT table_pa=%016llX, status=%hhd \r\n", pdpt_new_address, status);
            return status;
        }
        if (len > 0) {
            if (*current_idx >= len) {
                SimplePrint2Log("[ERROR] [TRACE] PDPT buffer full count=%llu \r\n", *current_idx);
                SimplePrint2Log("capacity=%llu \r\n", len);
                SimplePrint2Log("table_pa=%llu \r\n", pdpt_new_address);
                return VA_RECURSION_MAX_ARRAY_COUNT;
            }
            rs_array[*current_idx] = pdpt_new_address;
            *current_idx = *current_idx + 1;
        }
        // update
        pdpt_base = pdpt_new_address;
    }

    UINTN pd_entry = *(UINTN *) (pdpt_base + vpa.PDPTIndex * TABLE_STEP);
    UINTN pd_base = pd_entry & ~0xFFFULL;
    if ((pd_entry & 1ULL) == 0) {
        UINTN pd_new_address = 0;
        // create new table
        status = AllocatePage(&pd_new_address);
        if (status) {
            SimplePrint2Log("[ERROR] [ALLOC] PD va=%016llX status=%hhd \r\n", va, status);
            return status;
        }
        memset((void *) pd_new_address, 0, PAGE_SIZE);
        *(UINTN *) (pdpt_base + vpa.PDPTIndex * TABLE_STEP) = pd_new_address | PERMISSION_MASK_RW;
        SimplePrint2Log("[INFO]  [TABLE] link PD va=%016llX, pd_new_address=%016llX \r\n", va, pd_new_address);
        status = VirtualAddressCreatePhysical(pd_new_address, pd_new_address, rs_array, current_idx, len);
        if (status) {
            SimplePrint2Log("[ERROR] [TABLE] map PD table_pa=%016llX status=%hhd \r\n", pd_new_address, status);
            return status;
        }
        SimplePrint2Log("[INFO]  [TABLE] return PD va=%016llX, pd_new_address=%llu \r\n", va, pd_new_address);
        if (len > 0) {
            if (*current_idx >= len) {
                SimplePrint2Log("[ERROR] [TRACE] PD buffer full count=%llu \r\n", *current_idx);
                SimplePrint2Log("capacity=%llu \r\n", len);
                SimplePrint2Log("table_pa=%016llX \r\n", pd_new_address);
                return VA_RECURSION_MAX_ARRAY_COUNT;
            }
            rs_array[*current_idx] = pd_new_address;
            *current_idx = *current_idx + 1;
        }
        pd_base = pd_new_address;
    }

    UINTN d_entry = *(UINTN *) (pd_base + vpa.PDIndex * TABLE_STEP);
    UINTN d_base = d_entry & ~0xFFFULL;
    if ((d_entry & 1ULL) == 0) {
        UINTN d_new_address = 0;
        // create new table
        status = AllocatePage(&d_new_address);
        if (status) {
            SimplePrint2Log("[ERROR] [ALLOC] PT va=%016llX, pd_new_address=%hhd \r\n", va, status);
            return status;
        }
        memset((void *) d_new_address, 0, PAGE_SIZE);
        *(UINTN *) (pd_base + vpa.PDIndex * TABLE_STEP) = d_new_address | PERMISSION_MASK_RW;
        SimplePrint2Log("[INFO]  [TABLE] link PT va=%016llX, d_new_address=%016llX \r\n", va, d_new_address);
        status = VirtualAddressCreatePhysical(d_new_address, d_new_address, rs_array, current_idx, len);
        if (status) {
            SimplePrint2Log("[ERROR] [TABLE] map PT table_pa=%016llX, status=%hhd \r\n ", d_new_address, status);
            return status;
        }
        SimplePrint2Log("[INFO]  [TABLE] return PT va=%016llX, d_new_address=%016llX \r\n", va, d_new_address);
        if (len > 0) {
            if (*current_idx >= len) {
                SimplePrint2Log("[ERROR] [TRACE] PT buffer full count= %llu \r\n", *current_idx);
                SimplePrint2Log("capacity=%llu \r\n", len);
                SimplePrint2Log("table_pa=%016llX \r\n", d_new_address);
                return VA_RECURSION_MAX_ARRAY_COUNT;
            }
            rs_array[*current_idx] = d_new_address;
            *current_idx = *current_idx + 1;
        }
        d_base = d_new_address;
    }

    *(UINTN *) (d_base + vpa.DIndex * TABLE_STEP) = pa | PERMISSION_MASK_RW;

    return status;
}

int CheckX2XMapping(const UINTN address_array[], const UINTN len) {
    UINTN pa = 0;
    for (UINTN i = 0; i < len; i++) {
        const UINTN current_address = address_array[i];
        const int status = VirtualAddressMappingPhysical(current_address, &pa);
        if (status) {
            SimplePrint2Log("[ERROR] [CHECK] lookup failed index=%llu \r\n", i);
            SimplePrint2Log("va=%016llX \r\n", current_address);
            SimplePrint2Log("status=%hhd \r\n", status);
            return status;
        }
        if (pa != current_address) {
            SimplePrint2Log("[ERROR] [CHECK] identity mismatch index=%llu \r\n", i);
            SimplePrint2Log(" va=%016llX \r\n", current_address);
            SimplePrint2Log(" pa=%016llX \r\n", pa);
            print_string_c("\r\n");
            return ERROR;
        }
    }
    if (len > 0) {
        SimplePrint2Log("[PASS]  [CHECK] identity mappings checked=%llu \r\n", len);
    }
    return SUCCESSFUL;
}


// 问题: 内核如何直接访问这些物理页？
int MappingIdentityRange(const UINTN begin, const UINTN end) {
    int status = 0;
    UINTN bottom_page_start = begin & ~(PAGE_SIZE - 1ULL);
    UINTN rs = 0;
    const UINTN len = PAGE_SIZE / sizeof(UINTN);
    status = AllocatePage(&rs);
    if (status) {
        SimplePrint2Log("[ERROR] [ALLOC] trace buffer for range begin=%016llX, status=%hhd \r\n", begin, status);
        return status;
    }
    status = VirtualAddressCreatePhysical(rs,rs,NULL,NULL,0);
    if (status) {
        SimplePrint2Log("[ERROR] [CREATE MAPPING] failed  page_address: %016llX  \r\n", begin);
        return status;
    }
    SimplePrint2Log("[INFO] [RANGE] begin=%016llX \r\n", begin);
    SimplePrint2Log("end_exclusive=%016llX \r\n", end);
    while (bottom_page_start < end) {
        UINTN rs_start_idx = 0;
        status = VirtualAddressCreatePhysical(bottom_page_start, bottom_page_start, (UINTN *) rs, &rs_start_idx, len);
        if (status) {
            SimplePrint2Log("[ERROR] [RANGE] create va=%016llX, status=%hhd \r\n", bottom_page_start, status);
            return status;
        }
        status = CheckX2XMapping((UINTN *) rs, rs_start_idx);
        if (status) {
            SimplePrint2Log("[ERROR] [RANGE] verify child tables for va=%016llX, status=%hhd \r\n", bottom_page_start,
                            status);
            return status;
        }
        bottom_page_start += PAGE_SIZE;
    }
    SimplePrint2Log("[INFO]  [RANGE] identity mapping complete\r\n");
    return status;
}


int CheckKernelMainAddress(const BOOT_INFO *boot_info, const UINTN kernel_main_address) {
    SimplePrint2Log("[INFO]  [IMAGE] base=%016llX \r\n", boot_info->image_base);
    SimplePrint2Log("size_bytes=%016llX \r\n", boot_info->image_size);
    SimplePrint2Log("KernelMain=%016llX \r\n", kernel_main_address);
    SimplePrint2Log("\r\n");
    // UINTN kernel_main_address = (UINTN) &KernelMain;
    if (kernel_main_address >= boot_info->image_base && kernel_main_address < boot_info->image_base + boot_info->
        image_size) {
        SimplePrint2Log("[PASS]  [IMAGE] KernelMain within image\r\n");
        return SUCCESSFUL;
    }
    SimplePrint2Log("[ERROR] [IMAGE] KernelMain outside image\r\n");
    return ERROR;
}

int CheckKernelStackAddress(const UINTN kernel_stack_bottom, const UINTN kernel_stack_top,
                            const UINTN stack_val_address) {
    SimplePrint2Log("[INFO]  [STACK] bottom=%016llX \r\n", kernel_stack_bottom);
    SimplePrint2Log("top_exclusive=%016llX \r\n", kernel_stack_top);
    SimplePrint2Log("&status=%llu \r\n", stack_val_address);
    print_string_c("\r\n");
    if (kernel_stack_bottom <= stack_val_address && stack_val_address < kernel_stack_top) {
        SimplePrint2Log("[PASS]  [STACK] &status within stack\r\n");
        return SUCCESSFUL;
    }
    SimplePrint2Log("[ERROR] [STACK] &status outside stack\r\n");
    return ERROR;
}


int CheckKernelStackX2XMapping(const UINTN kernel_stack_bottom, const UINTN kernel_stack_top) {
    UINTN pa = 0;
    int status = VirtualAddressMappingPhysical(kernel_stack_bottom, &pa);
    SimplePrint2Log("[INFO]  [STACK] bottom va=%016llX, pa=%016llX, status=%hhd \r\n", kernel_stack_bottom, pa, status);
    if (pa != kernel_stack_bottom) {
        SimplePrint2Log("[ERROR] [STACK] bottom identity check failed\r\n");
        return ERROR;
    }

    status = VirtualAddressMappingPhysical((UINTN) &status, &pa);
    SimplePrint2Log("[INFO]  [STACK] &status va=%016llX, pa=%016llX, status=%hhd \r\n", (UINTN) &status, pa, status);

    if (pa != (UINTN) &status) {
        SimplePrint2Log("[ERROR] [STACK] &status identity check failed\r\n");
        return ERROR;
    }

    status = VirtualAddressMappingPhysical(kernel_stack_top - 1, &pa);
    SimplePrint2Log("[INFO]  [STACK] top-1 va=%016llX, pa=%016llX, status=%hhd \r\n", kernel_stack_top - 1, pa, status);

    if (pa != kernel_stack_top - 1) {
        SimplePrint2Log("[ERROR] [STACK] top-1 identity check failed\r\n");
        return ERROR;
    }

    return SUCCESSFUL;
}

void InitMDescriptor(const BOOT_INFO *boot_info, void *m_descriptor_p) {
    EFI_MEMORY_DESCRIPTOR *descriptors = boot_info->buffer_address;
    const UINTN total_count = boot_info->size / boot_info->descriptor_size;
    m_descriptor = m_descriptor_p; // 外部申请的足够大的内存 2kb
    // init
    m_descriptor->descriptor_size = boot_info->descriptor_size;
    m_descriptor->memory_map = descriptors;
    m_descriptor->descriptor_page_offset = 0;
    m_descriptor->map_idexs_len = 0;
    m_descriptor->map_indexs_cursor = 0;
    for (UINTN i = 0; i < total_count; i++) {
        const EFI_MEMORY_DESCRIPTOR *descriptor = (EFI_MEMORY_DESCRIPTOR *) (
            (UINT8 *) descriptors + boot_info->descriptor_size * i);
        if (descriptor->Type == 7) {
            m_descriptor->map_idxs[m_descriptor->map_idexs_len++] = i;
        }
    }
}

// KernelMain 栈帧依然是由 EFI 提供
// [efi_main]
// [PrintMemoryMap]
// [KernelMain]  <- Rsp
// 因为 KernelMain 也是一个函数
// 它需要储存到内存中 也需要页表
// 这个页表也是 EFI提供的
int KernelMain(const BOOT_INFO *boot_info, void *m_descriptor_p, const UINTN kernel_stack_bottom,
               const UINTN kernel_stack_top) {
    int status = 0;
    if ((status = CheckKernelMainAddress(boot_info, (UINTN) &KernelMain))) {
        return status;
    }
    InitMDescriptor(boot_info, m_descriptor_p);
    // 因为 ExitBootServices 已被调用 所以 Allocate 并不能被调用
    status = AllocatePage(&PML4PhysicalStartAddressRootTable); // 4kb
    if (status) {
        SimplePrint2Log("[ERROR] [ALLOC] PML4 status=%hhd \r\n", status);
        return status;
    }
    if (PML4PhysicalStartAddressRootTable == 0) {
        // skip zero of root table
        status = AllocatePage(&PML4PhysicalStartAddressRootTable);
        if (status) {
            SimplePrint2Log("[ERROR] [ALLOC] PML4 status=%hhd \r\n", status);
            return status;
        }
    }
    //  PML4PhysicalStartAddress 是一个变量 它有值 值是 PML4的物理地址
    //  例如 -> PML4PhysicalStartAddress(变量地址) -> Value (PML4 Table的物理地址)
    //  &PML4PhysicalStartAddress 会转换成一个指针  PML4PhysicalStartAddress_Point_Variable -> Value(PML4PhysicalStartAddress(变量地址))
    //  (void *)PML4PhysicalStartAddress 会先做左值转换 取出 Value (PML4 Table的物理地址) 再转换成一个指针. 这是我们希望的效果
    memset((void *) PML4PhysicalStartAddressRootTable, 0, PAGE_SIZE); // set 0
    SimplePrint2Log("[INFO]  [TABLE] PML4 root_pa=%016llX \r\n", PML4PhysicalStartAddressRootTable);
    if ((status = CheckKernelStackAddress(kernel_stack_bottom, kernel_stack_top, (UINTN) &status))) {
        return status;
    }
    // Mapping All Image
    status = MappingIdentityRange(boot_info->image_base, boot_info->image_base + boot_info->image_size);
    if (status) {
        SimplePrint2Log("[ERROR] [IMAGE] map image base=%016llX, status=%hhd \r\n", boot_info->image_base, status);
        return status;
    }
    // (UINTN)&PML4PhysicalStartAddressRootTable 这个是全局变量(存储这个变量的地址) 它是属于 image 范围的
    // PML4PhysicalStartAddressRootTable 属储存的 value 并不是属于
    // 也就是 我们要使用CR3 更新 那么也要映射这个地址
    status = VirtualAddressCreatePhysical(PML4PhysicalStartAddressRootTable, PML4PhysicalStartAddressRootTable,NULL,
                                          NULL, 0);
    if (status) {
        SimplePrint2Log("[ERROR] [TABLE] map PML4 root_pa=%016llX, status=%hhd \r\n", PML4PhysicalStartAddressRootTable,
                        status);
        return status;
    }
    const UINTN address_[] = {
        boot_info->image_base, (UINTN) &KernelMain, (UINTN) &VirtualAddressCreatePhysical,
        (UINTN) &PML4PhysicalStartAddressRootTable,
        (UINTN) &status, boot_info->image_base + boot_info->image_size - 1, (UINTN) &PML4PhysicalStartAddressRootTable,
        PML4PhysicalStartAddressRootTable
    };
    SimplePrint2Log("[INFO]  [CHECK] kernel addresses and PML4\r\n");
    if ((status = CheckX2XMapping(address_, sizeof(address_) / sizeof(UINTN)))) {
        return status;
    }
    return status;
}


#define EFI_SUCCESS           0ULL
#define EFI_LOAD_ERROR        0x8000000000000001ULL
#define EFI_INVALID_PARAMETER 0x8000000000000002ULL
#define EFI_BUFFER_TOO_SMALL  0x8000000000000005ULL
#define EFI_OUT_OF_RESOURCES  0x8000000000000009ULL


typedef EFI_STATUS (*HandleProtocol)(
    void *Handle, // 查询哪个对象？
    void *Protocol, // 查询该对象的什么信息？
    void **Interface // 查询结果保存在哪里？
);


// Physical Memory Layout:
// [Reserved][BootServices][   Conventional    ][Runtime]
//   ↓->-> [[page1][page2][page3]....](descriptor)
// ExitBootServices
// [Reserved][Recoverable][   Conventional    ][Runtime]

EFI_STATUS PrintMemoryMap(void *image_handle,
                          void *efi_sys_table,
                          EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *conout,
                          EFI_TEXT_STRING output,
                          void *boot_info) {
    void *boot_services = *(void **) ((UINT8 *) efi_sys_table + 0x60); // EFI_BOOT_SERVICES   *BootServices;

    // Get imageBase and imageSize
    EFI_STATUS status = EFI_SUCCESS;
    struct {
        unsigned long Data1;
        unsigned short Data2;
        unsigned short Data3;
        unsigned char Data4[8];
    } guid = {
        0x5B1B31A1,
        0x9562,
        0x11D2,
        {0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}
    };
    const HandleProtocol protocol_func = *(HandleProtocol *) ((UINT8 *) boot_services + 0x98);
    // 传递一个 void ** 得到的 interface 内存对象由函数方管理, copy 出需要的数据
    void *interface = NULL;
    status = protocol_func(image_handle, &guid, &interface);
    if (status != EFI_SUCCESS) {
        SimplePrint2Log("[ERROR] [UEFI] HandleProtocol(LoadedImage) status=%llu \r\n", status);
        return EFI_LOAD_ERROR;
    }
    const UINTN imageBase = *(UINTN *) (interface + 0x40);
    const UINTN imageSize = *(UINTN *) (interface + 0x48);

    const EFI_GET_MEMORY_MAP get_memory_map = *(EFI_GET_MEMORY_MAP *) ((UINT8 *) boot_services + 0x38);
    const EFI_FREE_POOL free_func = *(EFI_FREE_POOL *) ((UINT8 *) boot_services + 0x48);
    if (!free_func) return EFI_LOAD_ERROR;
    if (!get_memory_map) return 1;
    UINTN size = 0;
    UINTN map_key = 0;
    UINTN descriptor_size = 0;
    UINT32 descriptor_version = 0;
    status = get_memory_map(&size,NULL, &map_key, &descriptor_size, &descriptor_version);
    if (status != EFI_BUFFER_TOO_SMALL) return 1;
    const EFI_ALLOCATE_POOL allocate_pool = *(EFI_ALLOCATE_POOL *) ((UINT8 *) boot_services + 0x40);
    void *memory_map = NULL;
    // EfiLoaderData -> 2
    UINTN capacity = size + 2 * descriptor_size;
    status = allocate_pool(2, capacity, &memory_map);
    if (status != EFI_SUCCESS) {
        if (memory_map) free_func(memory_map);
        return EFI_LOAD_ERROR;
    }
    for (;;) {
        status = get_memory_map(&capacity, memory_map, &map_key, &descriptor_size, &descriptor_version);
        if (status == EFI_BUFFER_TOO_SMALL) {
            void *new_memory_map = NULL;
            status = allocate_pool(2, capacity, &new_memory_map);
            if (memory_map) free_func(memory_map);
            if (status != EFI_SUCCESS) {
                return EFI_LOAD_ERROR;
            }
            memory_map = new_memory_map;
        } else break;
    }
    if (!memory_map || status != EFI_SUCCESS) {
        if (memory_map) free_func(memory_map);
        return EFI_LOAD_ERROR;
    }
    if (descriptor_size < sizeof(EFI_MEMORY_DESCRIPTOR) || capacity % descriptor_size != 0) {
        if (memory_map) free_func(memory_map);
        return EFI_LOAD_ERROR;
    }
    // memory_map is array
    EFI_MEMORY_DESCRIPTOR *memory_map_efi = memory_map;
    const UINTN count = capacity / descriptor_size;
    CHAR16 message[1024];
    UINTN total_pages_count = 0;
    UINTN pos = 0;
    for (UINTN i = 0; i < count; i++) {
        const EFI_MEMORY_DESCRIPTOR *descriptor = (EFI_MEMORY_DESCRIPTOR *) (
            (UINT8 *) memory_map_efi + descriptor_size * i);
        if (descriptor->Type == 7) {
            total_pages_count += descriptor->NumberOfPages;
        }
    }
    pos = append_ascii(message, pos, "Type Of 7:");
    pos = append_ascii(message, pos, "\r");
    pos = append_ascii(message, pos, "\n");
    pos = append_ascii(message, pos, "TotalPagesCount:");
    pos = append_hex64(message, pos, total_pages_count);
    pos = append_ascii(message, pos, "\r");
    pos = append_ascii(message, pos, "\n");
    pos = append_ascii(message, pos, "TotalMemoryCapacity:");
    pos = append_hex64(message, pos, total_pages_count * PAGE_SIZE);
    pos = append_ascii(message, pos, " Bytes");
    pos = append_ascii(message, pos, "\r");
    pos = append_ascii(message, pos, "\n");
    message[pos] = 0;
    status = output(conout, message);
    if (status != EFI_SUCCESS) return EFI_LOAD_ERROR;
    // ExitBootServices
    for (;;) {
        const EXIT_BOOT_SERVICES exit_boot_services = *(EXIT_BOOT_SERVICES *) ((UINT8 *) boot_services + 0xE8);
        if (!exit_boot_services) {
            return EFI_LOAD_ERROR;
        }
        status = exit_boot_services(image_handle, map_key);
        if (status == EFI_SUCCESS) break;
        if (status == EFI_INVALID_PARAMETER) {
            // try again
            for (;;) {
                status = get_memory_map(&capacity, memory_map, &map_key, &descriptor_size, &descriptor_version);
                if (status == EFI_BUFFER_TOO_SMALL) {
                    void *new_memory_map = NULL;
                    status = allocate_pool(2, capacity, &new_memory_map);
                    if (memory_map) free_func(memory_map);
                    if (status != EFI_SUCCESS) {
                        return EFI_LOAD_ERROR;
                    }
                    memory_map = new_memory_map;
                } else if (status != EFI_SUCCESS) {
                    return EFI_LOAD_ERROR;
                } else break;
            }
        } else return EFI_LOAD_ERROR;
    }
    // set boot_info
    BOOT_INFO *bootinfo = boot_info;
    bootinfo->buffer_address = memory_map;
    bootinfo->size = capacity;
    bootinfo->map_key = map_key;
    bootinfo->total_pages = total_pages_count;
    bootinfo->descriptor_size = descriptor_size;
    bootinfo->descriptor_version = descriptor_version;
    bootinfo->image_base = imageBase;
    bootinfo->image_size = imageSize;
    return status;
}
