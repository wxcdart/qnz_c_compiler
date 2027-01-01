/**
 * @file pe_writer.c
 * @brief PE/COFF (PE32+) Executable and Object File Writer for ZeroCC (Sprint 246)
 */

#include "zero_cc/linker/pe_writer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "zero_cc/linker/coff_reader.h"
#include "zero_cc.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/linker/pe_unwind.h"
#include "zero_cc/linker/pe_data_ref.h"
#include "zero_cc/linker/pe_entry_stub.h"
#include "zero_cc/driver/elf_constructors.h"

static inline uint32_t pe_align_up(uint32_t val, uint32_t align) {
    if (align == 0) return val;
    return (val + align - 1) & ~(align - 1);
}

static bool zero_cc_pe_write_exe_internal(const char *filename,
                                          const uint8_t *full_text, size_t total_text_size,
                                          const uint8_t *rodata, size_t rodata_size,
                                          const uint8_t *data, size_t data_size,
                                          size_t bss_size,
                                          uint32_t entry_rva)
{
    if (!filename || !full_text) return false;

    FILE *f = fopen(filename, "wb");
    if (!f) return false;

    /* 4 Sections: .text, .rdata, .data, .idata */
    uint16_t num_sections = 4;
    uint32_t file_align = ZERO_CC_PE_FILE_ALIGNMENT;
    uint32_t sec_align = ZERO_CC_PE_SECTION_ALIGNMENT;

    /* Headers size: DOS(64) + stub(64) + PE sig(4) + COFF(20) + Opt(240) + SecHdrs(4*40=160) = 548 */
    uint32_t raw_headers_size = (uint32_t)(sizeof(ZeroCCDosHeader) + 64 + 4 +
                                           sizeof(ZeroCCCoffFileHeader) +
                                           sizeof(ZeroCCOptionalHeader64) +
                                           num_sections * sizeof(ZeroCCSectionHeader));
    uint32_t headers_size_aligned = pe_align_up(raw_headers_size, file_align);

    /* Section RVAs and file offsets */
    uint32_t text_rva = sec_align;
    uint32_t text_raw_off = headers_size_aligned;
    uint32_t text_raw_size = pe_align_up((uint32_t)total_text_size, file_align);
    uint32_t text_virt_size = pe_align_up((uint32_t)total_text_size, sec_align);

    uint32_t rdata_rva = text_rva + text_virt_size;
    uint32_t rdata_raw_off = text_raw_off + text_raw_size;
    uint32_t rdata_raw_size = pe_align_up((uint32_t)rodata_size, file_align);
    uint32_t rdata_virt_size = pe_align_up((uint32_t)(rodata_size > 0 ? rodata_size : 1), sec_align);

    uint32_t data_rva = rdata_rva + rdata_virt_size;
    uint32_t data_raw_off = rdata_raw_off + rdata_raw_size;
    uint32_t data_raw_size = pe_align_up((uint32_t)data_size, file_align);
    uint32_t data_virt_size = pe_align_up((uint32_t)(data_size + bss_size > 0 ? data_size + bss_size : 1), sec_align);

    uint32_t idata_rva = data_rva + data_virt_size;
    uint32_t idata_raw_off = data_raw_off + data_raw_size;

    /* Build .idata section contents:
     * - Import Directory Table (2 * 20 = 40 bytes)
     * - ILT (2 * 8 = 16 bytes)
     * - IAT (2 * 8 = 16 bytes)
     * - Hint/Name ("ExitProcess\0" = 14 bytes -> 16 bytes)
     * - DLL Name ("KERNEL32.dll\0" = 13 bytes -> 16 bytes)
     * Total idata size = 104 bytes -> aligned to file_align (512)
     */
    uint32_t idata_raw_size = file_align;
    uint32_t idata_virt_size = sec_align;
    uint8_t *idata_buf = (uint8_t *)calloc(1, idata_raw_size);
    if (!idata_buf) {
        fclose(f);
        return false;
    }

    uint32_t off_desc = 0;
    uint32_t off_ilt = 40;
    uint32_t off_iat = off_ilt + 16;
    uint32_t off_hint_name = off_iat + 16;
    uint32_t off_dll_name = off_hint_name + 16;

    /* Hint/Name entry: hint = 0, name = "ExitProcess" */
    idata_buf[off_hint_name] = 0;
    idata_buf[off_hint_name + 1] = 0;
    memcpy(idata_buf + off_hint_name + 2, "ExitProcess", 12);

    /* DLL Name: "KERNEL32.dll" */
    memcpy(idata_buf + off_dll_name, "KERNEL32.dll", 13);

    /* ILT and IAT entries point to hint/name RVA */
    uint64_t hint_name_rva = (uint64_t)(idata_rva + off_hint_name);
    memcpy(idata_buf + off_ilt, &hint_name_rva, sizeof(hint_name_rva));
    memcpy(idata_buf + off_iat, &hint_name_rva, sizeof(hint_name_rva));

    /* Import Descriptor */
    ZeroCCImportDescriptor *desc = (ZeroCCImportDescriptor *)(idata_buf + off_desc);
    desc->original_first_thunk = idata_rva + off_ilt;
    desc->name_rva = idata_rva + off_dll_name;
    desc->first_thunk = idata_rva + off_iat;

    /* Total virtual image size */
    uint32_t image_size = idata_rva + idata_virt_size;

    /* Construct Headers */
    ZeroCCDosHeader dos;
    memset(&dos, 0, sizeof(dos));
    dos.e_magic = ZERO_CC_PE_DOS_MAGIC;
    dos.e_cblp = 0x90;
    dos.e_cp = 0x03;
    dos.e_cparhdr = 0x04;
    dos.e_maxalloc = 0xFFFF;
    dos.e_sp = 0xB8;
    dos.e_lfarlc = 0x40;
    dos.e_lfanew = (uint32_t)(sizeof(ZeroCCDosHeader) + 64);

    uint8_t dos_stub[64] = {
        0x0e, 0x1f, 0xba, 0x0e, 0x00, 0xb4, 0x09, 0xcd, 0x21, 0xb8, 0x01, 0x4c, 0xcd, 0x21,
        'T', 'h', 'i', 's', ' ', 'p', 'r', 'o', 'g', 'r', 'a', 'm', ' ', 'c', 'a', 'n', 'n',
        'o', 't', ' ', 'b', 'e', ' ', 'r', 'u', 'n', ' ', 'i', 'n', ' ', 'D', 'O', 'S', ' ',
        'm', 'o', 'd', 'e', '.', '\r', '\r', '\n', '$', 0, 0, 0, 0, 0, 0, 0
    };

    uint32_t pe_sig = ZERO_CC_PE_SIGNATURE;

    ZeroCCCoffFileHeader coff;
    memset(&coff, 0, sizeof(coff));
    coff.machine = ZERO_CC_IMAGE_FILE_MACHINE_AMD64;
    coff.number_of_sections = num_sections;
    coff.time_date_stamp = (uint32_t)time(NULL);
    coff.size_of_optional_header = (uint16_t)sizeof(ZeroCCOptionalHeader64);
    coff.characteristics = ZERO_CC_IMAGE_FILE_EXECUTABLE_IMAGE |
                           ZERO_CC_IMAGE_FILE_LARGE_ADDRESS_AWARE;

    ZeroCCOptionalHeader64 opt;
    memset(&opt, 0, sizeof(opt));
    opt.magic = ZERO_CC_PE32PLUS_MAGIC;
    opt.major_linker_version = 1;
    opt.minor_linker_version = 0;
    opt.size_of_code = text_raw_size;
    opt.size_of_initialized_data = rdata_raw_size + data_raw_size + idata_raw_size;
    opt.size_of_uninitialized_data = (uint32_t)pe_align_up((uint32_t)bss_size, file_align);
    opt.address_of_entry_point = entry_rva;
    opt.base_of_code = text_rva;
    opt.image_base = ZERO_CC_PE_DEFAULT_IMAGE_BASE;
    opt.section_alignment = sec_align;
    opt.file_alignment = file_align;
    opt.major_operating_system_version = 6;
    opt.minor_operating_system_version = 0;
    opt.major_image_version = 0;
    opt.minor_image_version = 0;
    opt.major_subsystem_version = 6;
    opt.minor_subsystem_version = 0;
    opt.size_of_image = image_size;
    opt.size_of_headers = headers_size_aligned;
    opt.subsystem = ZERO_CC_IMAGE_SUBSYSTEM_WINDOWS_CUI;
    opt.dll_characteristics = 0x8160; /* DYNAMIC_BASE | HIGH_ENTROPY_VA | NX_COMPAT | TERMINAL_SERVER_AWARE */
    opt.size_of_stack_reserve = 0x100000; /* 1 MB */
    opt.size_of_stack_commit  = 0x10000;
    opt.size_of_heap_reserve  = 0x100000;
    opt.size_of_heap_commit   = 0x1000;
    opt.number_of_rva_and_sizes = 16;

    /* Directory 1: Import Directory */
    opt.data_directory[1].virtual_address = idata_rva;
    opt.data_directory[1].size = (uint32_t)sizeof(ZeroCCImportDescriptor) * 2;

    /* Directory 12: IAT */
    opt.data_directory[12].virtual_address = idata_rva + off_iat;
    opt.data_directory[12].size = 16;

    /* Section Headers */
    ZeroCCSectionHeader sec[4];
    memset(sec, 0, sizeof(sec));

    /* 1. .text */
    memcpy(sec[0].name, ".text\0\0\0", 8);
    sec[0].virtual_size = (uint32_t)total_text_size;
    sec[0].virtual_address = text_rva;
    sec[0].size_of_raw_data = text_raw_size;
    sec[0].pointer_to_raw_data = text_raw_off;
    sec[0].characteristics = ZERO_CC_IMAGE_SCN_CNT_CODE |
                             ZERO_CC_IMAGE_SCN_MEM_EXECUTE |
                             ZERO_CC_IMAGE_SCN_MEM_READ;

    /* 2. .rdata */
    memcpy(sec[1].name, ".rdata\0\0", 8);
    sec[1].virtual_size = (uint32_t)(rodata_size > 0 ? rodata_size : 1);
    sec[1].virtual_address = rdata_rva;
    sec[1].size_of_raw_data = rdata_raw_size;
    sec[1].pointer_to_raw_data = rdata_raw_off;
    sec[1].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                             ZERO_CC_IMAGE_SCN_MEM_READ;

    /* 3. .data */
    memcpy(sec[2].name, ".data\0\0\0", 8);
    sec[2].virtual_size = (uint32_t)(data_size + bss_size > 0 ? data_size + bss_size : 1);
    sec[2].virtual_address = data_rva;
    sec[2].size_of_raw_data = data_raw_size;
    sec[2].pointer_to_raw_data = data_raw_off;
    sec[2].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                             ZERO_CC_IMAGE_SCN_MEM_READ |
                             ZERO_CC_IMAGE_SCN_MEM_WRITE;

    /* 4. .idata */
    memcpy(sec[3].name, ".idata\0\0", 8);
    sec[3].virtual_size = idata_raw_size;
    sec[3].virtual_address = idata_rva;
    sec[3].size_of_raw_data = idata_raw_size;
    sec[3].pointer_to_raw_data = idata_raw_off;
    sec[3].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                             ZERO_CC_IMAGE_SCN_MEM_READ |
                             ZERO_CC_IMAGE_SCN_MEM_WRITE;

    /* Write headers */
    fwrite(&dos, 1, sizeof(dos), f);
    fwrite(dos_stub, 1, sizeof(dos_stub), f);
    fwrite(&pe_sig, 1, sizeof(pe_sig), f);
    fwrite(&coff, 1, sizeof(coff), f);
    fwrite(&opt, 1, sizeof(opt), f);
    fwrite(sec, 1, sizeof(sec), f);

    /* Pad headers block to headers_size_aligned */
    size_t written_hdr = sizeof(dos) + sizeof(dos_stub) + sizeof(pe_sig) +
                         sizeof(coff) + sizeof(opt) + sizeof(sec);
    while (written_hdr < headers_size_aligned) {
        fputc(0, f);
        written_hdr++;
    }

    /* Write .text */
    fwrite(full_text, 1, total_text_size, f);
    for (size_t i = total_text_size; i < text_raw_size; i++) fputc(0x90, f); /* nop pad */

    /* Write .rdata */
    if (rodata && rodata_size > 0) fwrite(rodata, 1, rodata_size, f);
    for (size_t i = rodata_size; i < rdata_raw_size; i++) fputc(0, f);

    /* Write .data */
    if (data && data_size > 0) fwrite(data, 1, data_size, f);
    for (size_t i = data_size; i < data_raw_size; i++) fputc(0, f);

    /* Write .idata */
    fwrite(idata_buf, 1, idata_raw_size, f);

    fclose(f);
    free(idata_buf);
    return true;
}

bool zero_cc_pe_write_exe(const char *filename,
                          const uint8_t *text, size_t text_size,
                          const uint8_t *rodata, size_t rodata_size,
                          const uint8_t *data, size_t data_size,
                          size_t bss_size,
                          uint32_t entry_text_offset)
{
    if (!filename) return false;

    size_t stub_size = 32;
    size_t total_text_size = stub_size + text_size;
    uint8_t *full_text = (uint8_t *)calloc(1, total_text_size > 0 ? total_text_size : 32);
    if (!full_text) return false;

    uint32_t sec_align = ZERO_CC_PE_SECTION_ALIGNMENT;
    uint32_t text_rva = sec_align;
    uint32_t text_virt_size = pe_align_up((uint32_t)total_text_size, sec_align);
    uint32_t rdata_rva = text_rva + text_virt_size;
    uint32_t rdata_virt_size = pe_align_up((uint32_t)(rodata_size > 0 ? rodata_size : 1), sec_align);
    uint32_t data_rva = rdata_rva + rdata_virt_size;
    uint32_t data_virt_size = pe_align_up((uint32_t)(data_size + bss_size > 0 ? data_size + bss_size : 1), sec_align);
    uint32_t idata_rva = data_rva + data_virt_size;
    uint32_t off_iat = 56;

    /* Assemble CRT stub:
     * sub rsp, 40
     * call <main>
     * mov ecx, eax
     * call [rip + iat_disp]
     * ret
     */
    full_text[0] = 0x48; full_text[1] = 0x83; full_text[2] = 0xEC; full_text[3] = 0x28;
    full_text[4] = 0xE8;
    int32_t call_main_disp = (int32_t)(stub_size + entry_text_offset - 9);
    memcpy(full_text + 5, &call_main_disp, 4);
    full_text[9] = 0x89; full_text[10] = 0xC1;
    full_text[11] = 0xFF; full_text[12] = 0x15;
    int32_t iat_disp = (int32_t)((idata_rva + off_iat) - (text_rva + 17));
    memcpy(full_text + 13, &iat_disp, 4);
    full_text[17] = 0xC3;

    if (text && text_size > 0) {
        memcpy(full_text + stub_size, text, text_size);
    }

    bool ok = zero_cc_pe_write_exe_internal(filename,
                                            full_text, total_text_size,
                                            rodata, rodata_size,
                                            data, data_size,
                                            bss_size,
                                            text_rva);
    free(full_text);
    return ok;
}

static const char *pe_get_dll_basename(const char *path) {
    if (!path || !path[0]) return "module.dll";
    const char *slash = strrchr(path, '/');
    const char *bslash = strrchr(path, '\\');
    const char *p = path;
    if (slash && slash >= p) p = slash + 1;
    if (bslash && bslash >= p) p = bslash + 1;
    return p;
}

/* Sprint 1586: one import classifier for both PE link paths; C symbols
 * route to ucrtbase.dll (UCRT). It does not export printf/scanf or the
 * stdin/stdout/stderr objects: virtual <stdio.h> wraps those over
 * __stdio_common functions and __acrt_iob_func under _WIN32. */
static const char *pe_classify_symbol_dll(const char *sym) {
    static const char *const kernel32[] = {
        "ExitProcess", "GetCommandLineA", "GetCommandLineW", "GetModuleHandleA",
        "GetModuleHandleW", "GetModuleFileNameA", "GetModuleFileNameW",
        "GetProcAddress", "LoadLibraryA", "LoadLibraryW", "FreeLibrary",
        "VirtualAlloc", "VirtualFree", "VirtualProtect", "Sleep", "GetLastError", "SetLastError",
        "GetStdHandle", "CreateFileA", "CreateFileW", "CloseHandle",
        "ReadFile", "WriteFile", "GetTickCount", "QueryPerformanceCounter",
        "QueryPerformanceFrequency", "GetCurrentProcess", "GetCurrentThread",
        "GetCurrentProcessId", "GetCurrentThreadId", "CreateThread", "WaitForSingleObject",
        "SetConsoleOutputCP", "GetConsoleOutputCP", "IsDebuggerPresent", "OutputDebugStringA",
        "OutputDebugStringW", "GetEnvironmentVariableA", "SetEnvironmentVariableA",
        "GetSystemInfo", "HeapAlloc", "HeapFree", "GetProcessHeap", "TlsAlloc", "TlsGetValue", "TlsSetValue", "TlsFree",
    };
    static const char *const user32[] = {
        "MessageBoxA", "MessageBoxW", "DefWindowProcA", "DefWindowProcW", "PostQuitMessage",
        "RegisterClassA", "RegisterClassW", "CreateWindowExA",
        "CreateWindowExW", "ShowWindow", "UpdateWindow", "GetMessageA", "GetMessageW",
        "TranslateMessage", "DispatchMessageA", "DispatchMessageW", "PeekMessageA",
        "PeekMessageW", "DestroyWindow", "LoadCursorA", "LoadIconA", "BeginPaint", "EndPaint", "GetDC", "ReleaseDC", "SetWindowTextA", "GetWindowTextA",
    };
    if (!sym) return "ucrtbase.dll";
    if (strncmp(sym, "__imp_", 6) == 0) sym += 6;
    for (size_t i = 0; i < sizeof(kernel32) / sizeof(kernel32[0]); i++) if (strcmp(sym, kernel32[i]) == 0) return "KERNEL32.dll";
    for (size_t i = 0; i < sizeof(user32) / sizeof(user32[0]); i++) if (strcmp(sym, user32[i]) == 0) return "USER32.dll";
    return "ucrtbase.dll";
}

typedef struct {
    char name[128];
    uint32_t rva_target_kind; /* 0 = function text_offset, 1 = global data_offset */
    uint32_t offset;
    bool is_bss;
} PeExportItem;

static int compare_export_items(const void *a, const void *b) {
    const PeExportItem *ea = (const PeExportItem *)a;
    const PeExportItem *eb = (const PeExportItem *)b;
    return strcmp(ea->name, eb->name);
}


static size_t pe_emit_call(uint8_t *dst, size_t at, size_t stub_size,
                           uint32_t target_off) {
    dst[at] = 0xE8;
    int32_t disp = (int32_t)(stub_size + target_off - (at + 5));
    memcpy(dst + at + 1, &disp, 4);
    return at + 5;
}

bool zero_cc_pe_write_binary_from_comp(const char *filename,
                                       ZeroCCCompiler *comp,
                                       const ZeroCCPeOptions *opts)
{
    if (!filename || !comp) return false;

    bool is_dll = opts ? opts->is_dll : false;
    bool is_gui = opts ? opts->is_gui : false;
    const char *dll_name_param = (opts && opts->dll_name) ? opts->dll_name : filename;
    const char *dll_name = pe_get_dll_basename(dll_name_param);

    /* 1. BSS calculation */
    size_t bss_size = 0;
    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
        if (gv->is_bss && !gv->is_tls && !gv->lto_eliminated) {
            size_t end = gv->data_offset + gv->size;
            if (end > bss_size) bss_size = end;
        }
    }

    /* 2. Collect Exports (for DLL, or non-static functions if DLL, or __declspec(dllexport)) */
    PeExportItem exports[1024];
    size_t num_exports = 0;
    for (size_t i = 0; i < comp->syms.function_count; i++) {
        ZeroCCFunction *f = &comp->syms.functions[i];
        if (!f->name[0] || f->is_prototype || f->is_external || f->is_object || f->lto_eliminated) continue;
        bool do_export = f->is_dllexport || (is_dll && !f->is_static);
        if (do_export && num_exports < 1024) {
            strncpy(exports[num_exports].name, f->name, sizeof(exports[num_exports].name) - 1);
            exports[num_exports].name[sizeof(exports[num_exports].name) - 1] = '\0';
            exports[num_exports].rva_target_kind = 0;
            exports[num_exports].offset = (uint32_t)f->text_offset;
            exports[num_exports].is_bss = false;
            num_exports++;
        }
    }
    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
        if (!gv->name[0] || gv->lto_eliminated || gv->is_tls) continue;
        bool do_export = gv->is_dllexport || (is_dll && !gv->is_static);
        if (do_export && num_exports < 1024) {
            strncpy(exports[num_exports].name, gv->name, sizeof(exports[num_exports].name) - 1);
            exports[num_exports].name[sizeof(exports[num_exports].name) - 1] = '\0';
            exports[num_exports].rva_target_kind = 1;
            exports[num_exports].offset = (uint32_t)gv->data_offset;
            exports[num_exports].is_bss = gv->is_bss;
            num_exports++;
        }
    }
    if (num_exports > 1) {
        qsort(exports, num_exports, sizeof(PeExportItem), compare_export_items);
    }
    bool has_edata = is_dll || (num_exports > 0);

    /* 3. Entry point detection */
    uint32_t entry_offset = 0;
    bool entry_found = false;
    bool entry_is_main = false;
    if (is_dll) {
        for (size_t i = 0; i < comp->syms.function_count; i++) {
            ZeroCCFunction *f = &comp->syms.functions[i];
            if (strcmp(f->name, "DllMain") == 0) {
                entry_offset = (uint32_t)f->text_offset;
                entry_found = true;
                break;
            }
        }
    } else if (is_gui) {
        for (size_t i = 0; i < comp->syms.function_count; i++) {
            ZeroCCFunction *f = &comp->syms.functions[i];
            if (strcmp(f->name, "WinMain") == 0) {
                entry_offset = (uint32_t)f->text_offset;
                entry_found = true;
                break;
            }
        }
        if (!entry_found) {
            for (size_t i = 0; i < comp->syms.function_count; i++) {
                ZeroCCFunction *f = &comp->syms.functions[i];
                if (strcmp(f->name, "main") == 0) {
                    entry_offset = (uint32_t)f->text_offset;
                    entry_found = entry_is_main = true;
                    break;
                }
            }
        }
    } else {
        for (size_t i = 0; i < comp->syms.function_count; i++) {
            ZeroCCFunction *f = &comp->syms.functions[i];
            if (strcmp(f->name, "main") == 0) {
                entry_offset = (uint32_t)f->text_offset;
                entry_found = entry_is_main = true;
                break;
            }
        }
        if (!entry_found) {
            for (size_t i = 0; i < comp->syms.function_count; i++) {
                ZeroCCFunction *f = &comp->syms.functions[i];
                if (strcmp(f->name, "WinMain") == 0) {
                    entry_offset = (uint32_t)f->text_offset;
                    entry_found = true;
                    break;
                }
            }
        }
    }

    /* 4. Collect Imports */
    typedef struct {
        char name[128];
        const char *dll;
        uint32_t iat_rva;
        uint32_t thunk_offset;
        uint32_t hint_name_off;
    } PeImportEntry;

    PeImportEntry imports[256];
    size_t num_imports = 0;

    if (!is_dll) {
        snprintf(imports[num_imports].name, sizeof(imports[num_imports].name), "ExitProcess");
        imports[num_imports].dll = "KERNEL32.dll";
        num_imports++;
        if (entry_is_main) {
            snprintf(imports[num_imports].name, sizeof(imports[num_imports].name), "GetCommandLineA");
            imports[num_imports++].dll = "KERNEL32.dll";
        }
    }

    for (size_t i = 0; i < comp->out.reloc_count; i++) {
        ZeroCCReloc *r = &comp->out.relocs[i];
        if (r->is_call || r->is_abs_call) {
            const char *sym = r->target_symbol;
            if (strncmp(sym, "__imp_", 6) == 0) sym += 6;
            const char *alias = (strncmp(sym, "__builtin_", 10) == 0) ? sym + 10 : NULL;
            ZeroCCFunction *tgt = zero_cc_find_function_by_symbol(comp, sym);
            if ((!tgt || tgt->is_prototype) && alias) tgt = zero_cc_find_function_by_symbol(comp, alias);
            if (!tgt || tgt->is_prototype || tgt->is_dllimport) {
                bool found = false;
                for (size_t j = 0; j < num_imports; j++) {
                    if (strcmp(imports[j].name, sym) == 0) {
                        found = true;
                        break;
                    }
                }
                if (!found && num_imports < 256) {
                    strncpy(imports[num_imports].name, sym, sizeof(imports[num_imports].name) - 1);
                    imports[num_imports].name[sizeof(imports[num_imports].name) - 1] = '\0';
                    imports[num_imports].dll = pe_classify_symbol_dll(sym);
                    num_imports++;
                }
            }
        } else if (strncmp(r->target_symbol, "__imp_", 6) == 0) {
            const char *sym = r->target_symbol + 6;
            bool found = false;
            for (size_t j = 0; j < num_imports; j++) {
                if (strcmp(imports[j].name, sym) == 0) {
                    found = true;
                    break;
                }
            }
            if (!found && num_imports < 256) {
                strncpy(imports[num_imports].name, sym, sizeof(imports[num_imports].name) - 1);
                imports[num_imports].name[sizeof(imports[num_imports].name) - 1] = '\0';
                imports[num_imports].dll = pe_classify_symbol_dll(sym);
                num_imports++;
            }
        }
    }

    /* An undefined function whose address the code takes without calling it. */
    for (size_t i = 0; i < comp->out.reloc_count; i++) {
        ZeroCCReloc *r = &comp->out.relocs[i];
        const char *sym = r->target_symbol;
        if (r->is_call || r->is_abs_call || strncmp(sym, "__imp_", 6) == 0 ||
            strncmp(sym, "__data_", 7) == 0 || find_global_var(comp, sym)) continue;
        ZeroCCFunction *fn = zero_cc_find_function_by_symbol(comp, sym);
        if (!fn || (!fn->is_prototype && !fn->is_dllimport)) continue;
        bool found = false;
        for (size_t j = 0; j < num_imports; j++) {
            if (strcmp(imports[j].name, sym) == 0) found = true;
        }
        if (!found && num_imports < 256) {
            snprintf(imports[num_imports].name, sizeof(imports[num_imports].name), "%s", sym);
            imports[num_imports].dll = pe_classify_symbol_dll(sym);
            num_imports++;
        }
    }

    /* A function whose address appears only in a static initializer. */
    for (size_t i = 0; i < comp->out.data_reloc_count; i++) {
        const ZeroCCDataReloc *dr = &comp->out.data_relocs[i];
        if (dr->target_kind != 3) continue;
        PeDataRef ref = pe_data_reloc_ref(comp, dr);
        if (ref.sec != PE_REF_EXTERN) continue;
        bool found = false;
        for (size_t j = 0; j < num_imports; j++) {
            if (strcmp(imports[j].name, ref.name) == 0) found = true;
        }
        if (!found && num_imports < 256) {
            snprintf(imports[num_imports].name, sizeof(imports[num_imports].name), "%s", ref.name);
            imports[num_imports].dll = pe_classify_symbol_dll(ref.name);
            num_imports++;
        }
    }

    /* Group imports by DLL */
    const char *dll_names[16];
    size_t num_dlls = 0;
    size_t dll_import_indices[16][256];
    size_t dll_import_counts[16];
    memset(dll_import_counts, 0, sizeof(dll_import_counts));

    for (size_t i = 0; i < num_imports; i++) {
        int d_idx = -1;
        for (size_t d = 0; d < num_dlls; d++) {
            if (strcmp(dll_names[d], imports[i].dll) == 0) {
                d_idx = (int)d;
                break;
            }
        }
        if (d_idx < 0 && num_dlls < 16) {
            d_idx = (int)num_dlls;
            dll_names[num_dlls++] = imports[i].dll;
        }
        if (d_idx >= 0 && dll_import_counts[d_idx] < 256) {
            dll_import_indices[d_idx][dll_import_counts[d_idx]++] = i;
        }
    }

    /* 5. Section and Header Sizing */
    bool has_seh = opts ? opts->emit_seh : false;
    uint16_t num_sections = has_edata ? 5 : 4;
    if (has_seh) num_sections += 2;
    uint32_t file_align = ZERO_CC_PE_FILE_ALIGNMENT;
    uint32_t sec_align = ZERO_CC_PE_SECTION_ALIGNMENT;

    uint32_t ctor_offs[256], dtor_offs[256];
    size_t nctor = zc_startup_offsets(comp, ZC_STARTUP_CTOR, ctor_offs, 256),
           ndtor = zc_startup_offsets(comp, ZC_STARTUP_DTOR, dtor_offs, 256);
    if (is_dll && ndtor > 0) {
        fprintf(stderr, "zerocc: error: destructor is not supported in pe mode "
                        "(--pe -shared DLL teardown)\n");
        return false;
    }
    if (nctor > 256 || ndtor > 256) {
        fprintf(stderr, "zerocc: error: too many constructors/destructors in pe mode (--pe)\n"); return false;
    }
    /* Stub: ctors; main(argc,argv); dtors; ExitProcess. An exe main
     * first parses GetCommandLineA (Sprint 1585, pe_entry_stub.h). */
    size_t stub_raw = is_dll ? (4 + 5 * nctor + 5 + 4 + 1)
                    : entry_is_main ? (PE_ARGV_STUB_RESERVE + 5 * (nctor + ndtor) + 32)
                             : (4 + 5 * nctor + 5 + 2 + 5 * ndtor + 2 + 6 + 1);
    size_t stub_size = (stub_raw + 15) & ~(size_t)15;
    if (stub_size < (is_dll ? 16u : 32u)) stub_size = is_dll ? 16 : 32;
    size_t thunks_size = num_imports * 8;
    size_t total_text_size = stub_size + comp->out.text_section.length + thunks_size;

    /* Build SEH .pdata/.xdata if requested.  Entries carry the stub
     * offset within .text; section RVAs are added below. */
    ZcPeUnwindTable unwind;
    memset(&unwind, 0, sizeof(unwind));
    if (has_seh && !zc_pe_build_unwind_table(comp, (uint32_t)stub_size, &unwind)) {
        return false;
    }

    uint32_t raw_headers_size = (uint32_t)(sizeof(ZeroCCDosHeader) + 64 + 4 +
                                           sizeof(ZeroCCCoffFileHeader) +
                                           sizeof(ZeroCCOptionalHeader64) +
                                           num_sections * sizeof(ZeroCCSectionHeader));
    uint32_t headers_size_aligned = pe_align_up(raw_headers_size, file_align);

    uint32_t text_rva = sec_align;
    uint32_t text_raw_off = headers_size_aligned;
    uint32_t text_raw_size = pe_align_up((uint32_t)total_text_size, file_align);
    uint32_t text_virt_size = pe_align_up((uint32_t)total_text_size, sec_align);

    uint32_t rdata_rva = text_rva + text_virt_size;
    uint32_t rdata_raw_off = text_raw_off + text_raw_size;
    uint32_t rdata_raw_size = pe_align_up((uint32_t)comp->out.rodata_section.length, file_align);
    uint32_t rdata_virt_size = pe_align_up((uint32_t)(comp->out.rodata_section.length > 0 ? comp->out.rodata_section.length : 1), sec_align);

    uint32_t data_rva = rdata_rva + rdata_virt_size;
    uint32_t data_raw_off = rdata_raw_off + rdata_raw_size;
    uint32_t data_raw_size = pe_align_up((uint32_t)comp->out.data_section.length, file_align);
    uint32_t data_virt_size = pe_align_up((uint32_t)(comp->out.data_section.length + bss_size > 0 ? comp->out.data_section.length + bss_size : 1), sec_align);

    uint32_t pdata_bytes = (uint32_t)(unwind.count * sizeof(ZeroCCRuntimeFunction));
    uint32_t xdata_bytes = (uint32_t)unwind.xdata_len;
    uint32_t pdata_rva = 0, pdata_raw_off = 0, pdata_raw_size = 0, pdata_virt_size = 0;
    uint32_t xdata_rva = 0, xdata_raw_off = 0, xdata_raw_size = 0, xdata_virt_size = 0;
    uint8_t *pdata_buf = NULL;

    uint32_t idata_rva = 0;
    uint32_t idata_raw_off = 0;

    if (has_seh) {
        pdata_rva = data_rva + data_virt_size;
        pdata_raw_off = data_raw_off + data_raw_size;
        pdata_raw_size = pe_align_up(pdata_bytes > 0 ? pdata_bytes : file_align, file_align);
        pdata_virt_size = pe_align_up(pdata_bytes > 0 ? pdata_bytes : sec_align, sec_align);

        xdata_rva = pdata_rva + pdata_virt_size;
        xdata_raw_off = pdata_raw_off + pdata_raw_size;
        xdata_raw_size = pe_align_up(xdata_bytes > 0 ? xdata_bytes : file_align, file_align);
        xdata_virt_size = pe_align_up(xdata_bytes > 0 ? xdata_bytes : sec_align, sec_align);

        pdata_buf = (uint8_t *)calloc(1, pdata_raw_size);
        for (size_t i = 0; i < unwind.count; i++) {
            ZeroCCRuntimeFunction *rf = (ZeroCCRuntimeFunction *)(pdata_buf + i * sizeof(ZeroCCRuntimeFunction));
            rf->begin_address = text_rva + unwind.entries[i].begin_address;
            rf->end_address   = text_rva + unwind.entries[i].end_address;
            rf->unwind_info_address = xdata_rva + unwind.entries[i].unwind_info_address;
        }

        idata_rva = xdata_rva + xdata_virt_size;
        idata_raw_off = xdata_raw_off + xdata_raw_size;
    } else {
        idata_rva = data_rva + data_virt_size;
        idata_raw_off = data_raw_off + data_raw_size;
    }

    /* 6. Lay out .idata */
    uint32_t cur_idata_off = (uint32_t)((num_dlls + 1) * sizeof(ZeroCCImportDescriptor));
    uint32_t off_ilt[16];
    uint32_t off_iat[16];
    for (size_t d = 0; d < num_dlls; d++) {
        off_ilt[d] = cur_idata_off;
        cur_idata_off += (uint32_t)((dll_import_counts[d] + 1) * sizeof(uint64_t));
    }
    for (size_t d = 0; d < num_dlls; d++) {
        off_iat[d] = cur_idata_off;
        cur_idata_off += (uint32_t)((dll_import_counts[d] + 1) * sizeof(uint64_t));
    }
    for (size_t i = 0; i < num_imports; i++) {
        imports[i].hint_name_off = cur_idata_off;
        uint32_t hsz = 2 + (uint32_t)strlen(imports[i].name) + 1;
        if (hsz & 1) hsz++; /* 2-byte alignment */
        cur_idata_off += hsz;
    }
    uint32_t off_dll_name[16];
    for (size_t d = 0; d < num_dlls; d++) {
        off_dll_name[d] = cur_idata_off;
        cur_idata_off += (uint32_t)(strlen(dll_names[d]) + 1);
    }

    uint32_t idata_raw_size = pe_align_up(cur_idata_off > 0 ? cur_idata_off : file_align, file_align);
    uint32_t idata_virt_size = pe_align_up(cur_idata_off > 0 ? cur_idata_off : sec_align, sec_align);
    uint8_t *idata_buf = (uint8_t *)calloc(1, idata_raw_size);
    if (!idata_buf) {
        if (pdata_buf) free(pdata_buf);
        zc_pe_free_unwind_table(&unwind);
        return false;
    }

    /* Populate .idata */
    for (size_t d = 0; d < num_dlls; d++) {
        memcpy(idata_buf + off_dll_name[d], dll_names[d], strlen(dll_names[d]) + 1);
    }
    for (size_t i = 0; i < num_imports; i++) {
        idata_buf[imports[i].hint_name_off + 0] = 0;
        idata_buf[imports[i].hint_name_off + 1] = 0;
        memcpy(idata_buf + imports[i].hint_name_off + 2, imports[i].name, strlen(imports[i].name) + 1);
    }
    for (size_t d = 0; d < num_dlls; d++) {
        for (size_t k = 0; k < dll_import_counts[d]; k++) {
            size_t imp_idx = dll_import_indices[d][k];
            uint64_t entry_rva = (uint64_t)(idata_rva + imports[imp_idx].hint_name_off);
            memcpy(idata_buf + off_ilt[d] + k * 8, &entry_rva, sizeof(uint64_t));
            memcpy(idata_buf + off_iat[d] + k * 8, &entry_rva, sizeof(uint64_t));
            imports[imp_idx].iat_rva = idata_rva + off_iat[d] + (uint32_t)(k * 8);
        }
        ZeroCCImportDescriptor *desc = (ZeroCCImportDescriptor *)(idata_buf + d * sizeof(ZeroCCImportDescriptor));
        desc->original_first_thunk = idata_rva + off_ilt[d];
        desc->time_date_stamp = 0;
        desc->forwarder_chain = 0;
        desc->name_rva = idata_rva + off_dll_name[d];
        desc->first_thunk = idata_rva + off_iat[d];
    }

    /* 7. Lay out .edata (if DLL) */
    uint32_t edata_rva = 0;
    uint32_t edata_raw_off = 0;
    uint32_t edata_raw_size = 0;
    uint32_t edata_virt_size = 0;
    uint8_t *edata_buf = NULL;
    uint32_t total_edata_bytes = 0;

    if (has_edata) {
        edata_rva = idata_rva + idata_virt_size;
        edata_raw_off = idata_raw_off + idata_raw_size;

        uint32_t off_eat = 40;
        uint32_t off_ent = off_eat + (uint32_t)(num_exports * 4);
        uint32_t off_eot = off_ent + (uint32_t)(num_exports * 4);
        uint32_t off_edata_dll_name = off_eot + (uint32_t)(num_exports * 2);
        uint32_t cur_str = off_edata_dll_name + (uint32_t)(strlen(dll_name) + 1);

        uint32_t exp_name_offsets[1024];
        for (size_t i = 0; i < num_exports; i++) {
            exp_name_offsets[i] = cur_str;
            cur_str += (uint32_t)(strlen(exports[i].name) + 1);
        }

        total_edata_bytes = cur_str;
        edata_raw_size = pe_align_up(total_edata_bytes > 0 ? total_edata_bytes : file_align, file_align);
        edata_virt_size = pe_align_up(total_edata_bytes > 0 ? total_edata_bytes : sec_align, sec_align);
        edata_buf = (uint8_t *)calloc(1, edata_raw_size);
        if (!edata_buf) {
            free(idata_buf);
            if (pdata_buf) free(pdata_buf);
            zc_pe_free_unwind_table(&unwind);
            return false;
        }

        ZeroCCExportDirectory *edir = (ZeroCCExportDirectory *)edata_buf;
        edir->characteristics = 0;
        edir->time_date_stamp = (uint32_t)time(NULL);
        edir->major_version = 0;
        edir->minor_version = 0;
        edir->name_rva = edata_rva + off_edata_dll_name;
        edir->ordinal_base = 1;
        edir->number_of_functions = (uint32_t)num_exports;
        edir->number_of_names = (uint32_t)num_exports;
        edir->address_of_functions = edata_rva + off_eat;
        edir->address_of_names = edata_rva + off_ent;
        edir->address_of_name_ordinals = edata_rva + off_eot;

        memcpy(edata_buf + off_edata_dll_name, dll_name, strlen(dll_name) + 1);

        for (size_t i = 0; i < num_exports; i++) {
            uint32_t sym_rva = 0;
            if (exports[i].rva_target_kind == 0) {
                sym_rva = text_rva + (uint32_t)stub_size + exports[i].offset;
            } else {
                sym_rva = data_rva + exports[i].offset;
                if (exports[i].is_bss) sym_rva += (uint32_t)comp->out.data_section.length;
            }
            memcpy(edata_buf + off_eat + i * 4, &sym_rva, 4);

            uint32_t name_rva = edata_rva + exp_name_offsets[i];
            memcpy(edata_buf + off_ent + i * 4, &name_rva, 4);

            uint16_t ordinal = (uint16_t)i;
            memcpy(edata_buf + off_eot + i * 2, &ordinal, 2);

            memcpy(edata_buf + exp_name_offsets[i], exports[i].name, strlen(exports[i].name) + 1);
        }
    }

    uint32_t image_size = has_edata ? (edata_rva + edata_virt_size) : (idata_rva + idata_virt_size);

    /* 8. Build .text */
    uint8_t *full_text = (uint8_t *)calloc(1, total_text_size > 0 ? total_text_size : 32);
    if (!full_text) {
        free(idata_buf);
        if (edata_buf) free(edata_buf);
        if (pdata_buf) free(pdata_buf);
        zc_pe_free_unwind_table(&unwind);
        return false;
    }

    {
        size_t at = 0;
        if (!is_dll && entry_is_main) {
            uint32_t getcmd_iat = 0;
            for (size_t j = 0; j < num_imports; j++) if (strcmp(imports[j].name, "GetCommandLineA") == 0) getcmd_iat = imports[j].iat_rva;
            at = pe_emit_argv_parse(full_text, 0, text_rva, getcmd_iat);
        } else { full_text[at++] = 0x48; full_text[at++] = 0x83; full_text[at++] = 0xEC; full_text[at++] = 0x28; }
        for (size_t i = 0; i < nctor; i++)
            at = pe_emit_call(full_text, at, stub_size, ctor_offs[i]);
        if (!is_dll && entry_is_main) at = pe_emit_argv_regs(full_text, at);
        if (is_dll) {
            if (entry_found) {
                at = pe_emit_call(full_text, at, stub_size, entry_offset);
            } else {
                full_text[at++] = 0xB8; full_text[at++] = 0x01;
                full_text[at++] = 0x00; full_text[at++] = 0x00;
                full_text[at++] = 0x00; /* mov eax,1 */
            }
            full_text[at++] = 0x48; full_text[at++] = 0x83;
            full_text[at++] = 0xC4; full_text[at++] = 0x28; /* add rsp,40 */
            full_text[at++] = 0xC3;
        } else {
            at = pe_emit_call(full_text, at, stub_size, entry_offset);
            full_text[at++] = 0x89; full_text[at++] = 0xC3; /* mov ebx,eax */
            for (size_t i = 0; i < ndtor; i++)
                at = pe_emit_call(full_text, at, stub_size, dtor_offs[i]);
            full_text[at++] = 0x89; full_text[at++] = 0xD9; /* mov ecx,ebx */
            full_text[at++] = 0xFF; full_text[at++] = 0x15;
            size_t exit_idx = 0;
            for (size_t j = 0; j < num_imports; j++) {
                if (strcmp(imports[j].name, "ExitProcess") == 0) { exit_idx = j; break; }
            }
            int32_t iat_disp = (int32_t)(imports[exit_idx].iat_rva -
                                         (text_rva + at + 4));
            memcpy(full_text + at, &iat_disp, 4);
            at += 4;
            full_text[at++] = 0xC3;
        }
        while (at < stub_size) full_text[at++] = 0x90;
    }

    if (comp->out.text_section.data && comp->out.text_section.length > 0) {
        memcpy(full_text + stub_size, comp->out.text_section.data, comp->out.text_section.length);
    }

    /* Build thunks */
    for (size_t k = 0; k < num_imports; k++) {
        uint32_t thunk_off = (uint32_t)(stub_size + comp->out.text_section.length + k * 8);
        imports[k].thunk_offset = thunk_off;
        full_text[thunk_off + 0] = 0xFF;
        full_text[thunk_off + 1] = 0x25;
        int32_t disp = (int32_t)(imports[k].iat_rva - (text_rva + thunk_off + 6));
        memcpy(full_text + thunk_off + 2, &disp, 4);
        full_text[thunk_off + 6] = 0x90;
        full_text[thunk_off + 7] = 0x90;
    }

    /* Apply relocations */
    for (size_t i = 0; i < comp->out.reloc_count; i++) {
        ZeroCCReloc *r = &comp->out.relocs[i];
        if (r->is_call) {
            const char *sym = r->target_symbol;
            const char *lookup_sym = sym;
            if (strncmp(lookup_sym, "__imp_", 6) == 0) lookup_sym += 6;
            const char *alias = (strncmp(lookup_sym, "__builtin_", 10) == 0) ? lookup_sym + 10 : NULL;
            ZeroCCFunction *tgt = zero_cc_find_function_by_symbol(comp, lookup_sym);
            if ((!tgt || tgt->is_prototype) && alias) tgt = zero_cc_find_function_by_symbol(comp, alias);
            if (tgt && !tgt->is_prototype && !tgt->is_dllimport) {
                int32_t rel = (int32_t)(tgt->text_offset - (r->text_patch_offset + 4));
                memcpy(full_text + stub_size + r->text_patch_offset, &rel, 4);
            } else {
                for (size_t k = 0; k < num_imports; k++) {
                    if (strcmp(imports[k].name, lookup_sym) == 0) {
                        int32_t rel = (int32_t)((imports[k].thunk_offset - stub_size) - (r->text_patch_offset + 4));
                        memcpy(full_text + stub_size + r->text_patch_offset, &rel, 4);
                        break;
                    }
                }
            }
        } else if (r->is_abs_call) {
            const char *sym = r->target_symbol;
            const char *lookup_sym = sym;
            if (strncmp(lookup_sym, "__imp_", 6) == 0) lookup_sym += 6;
            const char *alias = (strncmp(lookup_sym, "__builtin_", 10) == 0) ? lookup_sym + 10 : NULL;
            ZeroCCFunction *tgt = zero_cc_find_function_by_symbol(comp, lookup_sym);
            if ((!tgt || tgt->is_prototype) && alias) tgt = zero_cc_find_function_by_symbol(comp, alias);
            if (tgt && !tgt->is_prototype && !tgt->is_dllimport) {
                uint64_t va = ZERO_CC_PE_DEFAULT_IMAGE_BASE + text_rva + (uint64_t)stub_size + (uint64_t)tgt->text_offset;
                memcpy(full_text + stub_size + r->text_patch_offset, &va, 8);
            } else {
                for (size_t k = 0; k < num_imports; k++) {
                    if (strcmp(imports[k].name, lookup_sym) == 0) {
                        uint64_t va = ZERO_CC_PE_DEFAULT_IMAGE_BASE + text_rva + (uint64_t)imports[k].thunk_offset;
                        memcpy(full_text + stub_size + r->text_patch_offset, &va, 8);
                        break;
                    }
                }
            }
        } else if (strncmp(r->target_symbol, "__data_", 7) == 0) {
            ZeroCCGlobalVar *gv = find_global_var(comp, r->target_symbol + 7);
            if (gv) {
                uint32_t target_rva = data_rva + (uint32_t)gv->data_offset;
                if (gv->is_bss) target_rva += (uint32_t)comp->out.data_section.length;
                int32_t rel = (int32_t)(target_rva - (text_rva + stub_size + r->text_patch_offset + 4));
                memcpy(full_text + stub_size + r->text_patch_offset, &rel, 4);
            }
        } else if (strncmp(r->target_symbol, "__imp_", 6) == 0) {
            const char *sym = r->target_symbol + 6;
            for (size_t k = 0; k < num_imports; k++) {
                if (strcmp(imports[k].name, sym) == 0) {
                    uint64_t va = ZERO_CC_PE_DEFAULT_IMAGE_BASE + imports[k].iat_rva;
                    memcpy(full_text + stub_size + r->text_patch_offset, &va, 8);
                    break;
                }
            }
        } else {
            ZeroCCGlobalVar *gv = find_global_var(comp, r->target_symbol);
            if (gv) {
                uint64_t va = ZERO_CC_PE_DEFAULT_IMAGE_BASE + data_rva + (uint64_t)gv->data_offset;
                if (gv->is_bss) va += (uint64_t)comp->out.data_section.length;
                memcpy(full_text + stub_size + r->text_patch_offset, &va, 8);
            } else {
                /* The address of a function: defined here, or through its thunk. */
                ZeroCCFunction *fn = zero_cc_find_function_by_symbol(comp, r->target_symbol);
                uint64_t va = 0;
                if (fn && !fn->is_prototype && !fn->is_dllimport) {
                    va = ZERO_CC_PE_DEFAULT_IMAGE_BASE + text_rva + (uint64_t)stub_size + fn->text_offset;
                } else {
                    for (size_t k = 0; k < num_imports; k++) {
                        if (strcmp(imports[k].name, r->target_symbol) == 0) {
                            va = ZERO_CC_PE_DEFAULT_IMAGE_BASE + text_rva + (uint64_t)imports[k].thunk_offset;
                        }
                    }
                }
                if (va) memcpy(full_text + stub_size + r->text_patch_offset, &va, 8);
            }
        }
    }

    for (size_t i = 0; i < comp->out.str_reloc_count; i++) {
        ZeroCCStringReloc *sr = &comp->out.str_relocs[i];
        uint32_t target_rva = rdata_rva + (uint32_t)sr->rodata_offset;
        uint32_t rip_at_next = text_rva + (uint32_t)stub_size + (uint32_t)sr->text_patch_offset + 4;
        int32_t rel = (int32_t)(target_rva - rip_at_next);
        memcpy(full_text + stub_size + sr->text_patch_offset, &rel, 4);
    }

    for (size_t i = 0; i < comp->out.data_reloc_count; i++) {
        const ZeroCCDataReloc *dr = &comp->out.data_relocs[i];
        size_t size = pe_data_reloc_size(comp, dr);
        if (size == 0) continue;
        uint8_t *slot = (uint8_t *)comp->out.data_section.data + dr->data_patch_offset;
        if (dr->target_kind == 6) {
            int64_t diff = (int64_t)dr->target_data_offset;
            memcpy(slot, &diff, size);
            continue;
        }
        PeDataRef ref = pe_data_reloc_ref(comp, dr);
        uint64_t rva = 0;
        if (ref.sec == PE_REF_TEXT) rva = text_rva + stub_size + ref.off;
        else if (ref.sec == PE_REF_DATA) rva = data_rva + ref.off;
        else if (ref.sec == PE_REF_RDATA) rva = rdata_rva + ref.off;
        else if (ref.sec == PE_REF_BSS) rva = data_rva + comp->out.data_section.length + ref.off;
        else {
            for (size_t k = 0; k < num_imports; k++) {
                if (strcmp(imports[k].name, ref.name) == 0) rva = text_rva + imports[k].thunk_offset + ref.off;
            }
            if (rva == 0) fprintf(stderr, "zerocc: undefined reference to '%s'\n", ref.name);
        }
        uint64_t va = rva ? ZERO_CC_PE_DEFAULT_IMAGE_BASE + rva : 0;
        memcpy(slot, &va, size);
    }

    /* 9. Construct Headers */
    FILE *f = fopen(filename, "wb");
    if (!f) {
        free(full_text);
        free(idata_buf);
        if (edata_buf) free(edata_buf);
        if (pdata_buf) free(pdata_buf);
        zc_pe_free_unwind_table(&unwind);
        return false;
    }

    ZeroCCDosHeader dos;
    memset(&dos, 0, sizeof(dos));
    dos.e_magic = ZERO_CC_PE_DOS_MAGIC;
    dos.e_cblp = 0x90;
    dos.e_cp = 0x03;
    dos.e_cparhdr = 0x04;
    dos.e_maxalloc = 0xFFFF;
    dos.e_sp = 0xB8;
    dos.e_lfarlc = 0x40;
    dos.e_lfanew = (uint32_t)(sizeof(ZeroCCDosHeader) + 64);

    uint8_t dos_stub[64] = {
        0x0e, 0x1f, 0xba, 0x0e, 0x00, 0xb4, 0x09, 0xcd, 0x21, 0xb8, 0x01, 0x4c, 0xcd, 0x21,
        'T', 'h', 'i', 's', ' ', 'p', 'r', 'o', 'g', 'r', 'a', 'm', ' ', 'c', 'a', 'n', 'n',
        'o', 't', ' ', 'b', 'e', ' ', 'r', 'u', 'n', ' ', 'i', 'n', ' ', 'D', 'O', 'S', ' ',
        'm', 'o', 'd', 'e', '.', '\r', '\r', '\n', '$', 0, 0, 0, 0, 0, 0, 0
    };

    uint32_t pe_sig = ZERO_CC_PE_SIGNATURE;

    ZeroCCCoffFileHeader coff;
    memset(&coff, 0, sizeof(coff));
    coff.machine = ZERO_CC_IMAGE_FILE_MACHINE_AMD64;
    coff.number_of_sections = num_sections;
    coff.time_date_stamp = (uint32_t)time(NULL);
    coff.size_of_optional_header = (uint16_t)sizeof(ZeroCCOptionalHeader64);
    coff.characteristics = ZERO_CC_IMAGE_FILE_EXECUTABLE_IMAGE |
                           ZERO_CC_IMAGE_FILE_LARGE_ADDRESS_AWARE;
    if (is_dll) coff.characteristics |= ZERO_CC_IMAGE_FILE_DLL;

    ZeroCCOptionalHeader64 opt;
    memset(&opt, 0, sizeof(opt));
    opt.magic = ZERO_CC_PE32PLUS_MAGIC;
    opt.major_linker_version = 1;
    opt.minor_linker_version = 0;
    opt.size_of_code = text_raw_size;
    opt.size_of_initialized_data = rdata_raw_size + data_raw_size + idata_raw_size + edata_raw_size;
    if (has_seh) {
        opt.size_of_initialized_data += pdata_raw_size + xdata_raw_size;
    }
    opt.size_of_uninitialized_data = (uint32_t)pe_align_up((uint32_t)bss_size, file_align);
    opt.address_of_entry_point = text_rva;
    opt.base_of_code = text_rva;
    opt.image_base = ZERO_CC_PE_DEFAULT_IMAGE_BASE;
    opt.section_alignment = sec_align;
    opt.file_alignment = file_align;
    opt.major_operating_system_version = 6;
    opt.minor_operating_system_version = 0;
    opt.major_image_version = 0;
    opt.minor_image_version = 0;
    opt.major_subsystem_version = 6;
    opt.minor_subsystem_version = 0;
    opt.size_of_image = image_size;
    opt.size_of_headers = headers_size_aligned;
    opt.subsystem = is_gui ? ZERO_CC_IMAGE_SUBSYSTEM_WINDOWS_GUI : ZERO_CC_IMAGE_SUBSYSTEM_WINDOWS_CUI;
    opt.dll_characteristics = 0x8160;
    opt.size_of_stack_reserve = 0x100000;
    opt.size_of_stack_commit  = 0x10000;
    opt.size_of_heap_reserve  = 0x100000;
    opt.size_of_heap_commit   = 0x1000;
    opt.number_of_rva_and_sizes = 16;

    if (has_edata) {
        opt.data_directory[ZERO_CC_IMAGE_DIRECTORY_ENTRY_EXPORT].virtual_address = edata_rva;
        opt.data_directory[ZERO_CC_IMAGE_DIRECTORY_ENTRY_EXPORT].size = total_edata_bytes;
    }
    if (num_dlls > 0) {
        opt.data_directory[ZERO_CC_IMAGE_DIRECTORY_ENTRY_IMPORT].virtual_address = idata_rva;
        opt.data_directory[ZERO_CC_IMAGE_DIRECTORY_ENTRY_IMPORT].size = (uint32_t)((num_dlls + 1) * sizeof(ZeroCCImportDescriptor));

        opt.data_directory[ZERO_CC_IMAGE_DIRECTORY_ENTRY_IAT].virtual_address = idata_rva + off_iat[0];
        uint32_t total_iat_len = (off_iat[num_dlls - 1] + (uint32_t)((dll_import_counts[num_dlls - 1] + 1) * 8)) - off_iat[0];
        opt.data_directory[ZERO_CC_IMAGE_DIRECTORY_ENTRY_IAT].size = total_iat_len;
    }
    if (has_seh && pdata_bytes > 0) {
        opt.data_directory[ZERO_CC_IMAGE_DIRECTORY_ENTRY_EXCEPTION].virtual_address = pdata_rva;
        opt.data_directory[ZERO_CC_IMAGE_DIRECTORY_ENTRY_EXCEPTION].size = pdata_bytes;
    }

    ZeroCCSectionHeader sec[8];
    memset(sec, 0, sizeof(sec));
    size_t sec_idx = 0;

    /* 1. .text */
    memcpy(sec[sec_idx].name, ".text\0\0\0", 8);
    sec[sec_idx].virtual_size = (uint32_t)total_text_size;
    sec[sec_idx].virtual_address = text_rva;
    sec[sec_idx].size_of_raw_data = text_raw_size;
    sec[sec_idx].pointer_to_raw_data = text_raw_off;
    sec[sec_idx].characteristics = ZERO_CC_IMAGE_SCN_CNT_CODE |
                                   ZERO_CC_IMAGE_SCN_MEM_EXECUTE |
                                   ZERO_CC_IMAGE_SCN_MEM_READ;
    sec_idx++;

    /* 2. .rdata */
    memcpy(sec[sec_idx].name, ".rdata\0\0", 8);
    sec[sec_idx].virtual_size = (uint32_t)(comp->out.rodata_section.length > 0 ? comp->out.rodata_section.length : 1);
    sec[sec_idx].virtual_address = rdata_rva;
    sec[sec_idx].size_of_raw_data = rdata_raw_size;
    sec[sec_idx].pointer_to_raw_data = rdata_raw_off;
    sec[sec_idx].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                                   ZERO_CC_IMAGE_SCN_MEM_READ;
    sec_idx++;

    /* 3. .data */
    memcpy(sec[sec_idx].name, ".data\0\0\0", 8);
    sec[sec_idx].virtual_size = (uint32_t)(comp->out.data_section.length + bss_size > 0 ? comp->out.data_section.length + bss_size : 1);
    sec[sec_idx].virtual_address = data_rva;
    sec[sec_idx].size_of_raw_data = data_raw_size;
    sec[sec_idx].pointer_to_raw_data = data_raw_off;
    sec[sec_idx].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                                   ZERO_CC_IMAGE_SCN_MEM_READ |
                                   ZERO_CC_IMAGE_SCN_MEM_WRITE;
    sec_idx++;

    /* 4. .pdata & .xdata (if SEH) */
    if (has_seh) {
        memcpy(sec[sec_idx].name, ".pdata\0\0", 8);
        sec[sec_idx].virtual_size = pdata_bytes;
        sec[sec_idx].virtual_address = pdata_rva;
        sec[sec_idx].size_of_raw_data = pdata_raw_size;
        sec[sec_idx].pointer_to_raw_data = pdata_raw_off;
        sec[sec_idx].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                                       ZERO_CC_IMAGE_SCN_MEM_READ;
        sec_idx++;

        memcpy(sec[sec_idx].name, ".xdata\0\0", 8);
        sec[sec_idx].virtual_size = xdata_bytes;
        sec[sec_idx].virtual_address = xdata_rva;
        sec[sec_idx].size_of_raw_data = xdata_raw_size;
        sec[sec_idx].pointer_to_raw_data = xdata_raw_off;
        sec[sec_idx].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                                       ZERO_CC_IMAGE_SCN_MEM_READ;
        sec_idx++;
    }

    /* 5. .idata */
    memcpy(sec[sec_idx].name, ".idata\0\0", 8);
    sec[sec_idx].virtual_size = idata_raw_size;
    sec[sec_idx].virtual_address = idata_rva;
    sec[sec_idx].size_of_raw_data = idata_raw_size;
    sec[sec_idx].pointer_to_raw_data = idata_raw_off;
    sec[sec_idx].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                                   ZERO_CC_IMAGE_SCN_MEM_READ |
                                   ZERO_CC_IMAGE_SCN_MEM_WRITE;
    sec_idx++;

    /* 6. .edata (if DLL) */
    if (has_edata) {
        memcpy(sec[sec_idx].name, ".edata\0\0", 8);
        sec[sec_idx].virtual_size = edata_virt_size;
        sec[sec_idx].virtual_address = edata_rva;
        sec[sec_idx].size_of_raw_data = edata_raw_size;
        sec[sec_idx].pointer_to_raw_data = edata_raw_off;
        sec[sec_idx].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                                       ZERO_CC_IMAGE_SCN_MEM_READ;
        sec_idx++;
    }

    /* Write headers */
    fwrite(&dos, 1, sizeof(dos), f);
    fwrite(dos_stub, 1, sizeof(dos_stub), f);
    fwrite(&pe_sig, 1, sizeof(pe_sig), f);
    fwrite(&coff, 1, sizeof(coff), f);
    fwrite(&opt, 1, sizeof(opt), f);
    fwrite(sec, 1, num_sections * sizeof(ZeroCCSectionHeader), f);

    size_t written_hdr = sizeof(dos) + sizeof(dos_stub) + sizeof(pe_sig) +
                         sizeof(coff) + sizeof(opt) + num_sections * sizeof(ZeroCCSectionHeader);
    while (written_hdr < headers_size_aligned) {
        fputc(0, f);
        written_hdr++;
    }

    /* Write .text */
    fwrite(full_text, 1, total_text_size, f);
    for (size_t i = total_text_size; i < text_raw_size; i++) fputc(0x90, f);

    /* Write .rdata */
    if (comp->out.rodata_section.data && comp->out.rodata_section.length > 0) {
        fwrite(comp->out.rodata_section.data, 1, comp->out.rodata_section.length, f);
    }
    for (size_t i = comp->out.rodata_section.length; i < rdata_raw_size; i++) fputc(0, f);

    /* Write .data */
    if (comp->out.data_section.data && comp->out.data_section.length > 0) {
        fwrite(comp->out.data_section.data, 1, comp->out.data_section.length, f);
    }
    for (size_t i = comp->out.data_section.length; i < data_raw_size; i++) fputc(0, f);

    /* Write .pdata & .xdata (if SEH) */
    if (has_seh) {
        if (pdata_buf) fwrite(pdata_buf, 1, pdata_raw_size, f);
        if (unwind.xdata) fwrite(unwind.xdata, 1, unwind.xdata_len, f);
        for (size_t i = unwind.xdata_len; i < xdata_raw_size; i++) fputc(0, f);
    }

    /* Write .idata */
    fwrite(idata_buf, 1, idata_raw_size, f);

    /* Write .edata (if DLL) */
    if (has_edata && edata_buf) {
        fwrite(edata_buf, 1, edata_raw_size, f);
    }

    fclose(f);
    free(full_text);
    free(idata_buf);
    if (edata_buf) free(edata_buf);
    if (pdata_buf) free(pdata_buf);
    zc_pe_free_unwind_table(&unwind);
    return true;
    if (edata_buf) free(edata_buf);
    return true;
}

bool zero_cc_pe_write_exe_from_comp(const char *filename, ZeroCCCompiler *comp) {
    ZeroCCPeOptions opts;
    memset(&opts, 0, sizeof(opts));
    return zero_cc_pe_write_binary_from_comp(filename, comp, &opts);
}

bool zero_cc_pe_write_dll_from_comp(const char *filename, ZeroCCCompiler *comp) {
    ZeroCCPeOptions opts;
    memset(&opts, 0, sizeof(opts));
    opts.is_dll = true;
    opts.dll_name = filename;
    return zero_cc_pe_write_binary_from_comp(filename, comp, &opts);
}

bool zero_cc_pe_write_coff_obj(const char *filename,
                               const uint8_t *text, size_t text_size,
                               const uint8_t *rodata, size_t rodata_size,
                               const uint8_t *data, size_t data_size)
{
    if (!filename) return false;

    FILE *f = fopen(filename, "wb");
    if (!f) return false;

    uint16_t num_sections = 3; /* .text, .data, .rdata */
    ZeroCCCoffFileHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.machine = ZERO_CC_IMAGE_FILE_MACHINE_AMD64;
    hdr.number_of_sections = num_sections;
    hdr.time_date_stamp = (uint32_t)time(NULL);
    hdr.size_of_optional_header = 0;
    hdr.characteristics = 0;

    uint32_t header_size = (uint32_t)(sizeof(ZeroCCCoffFileHeader) +
                                      num_sections * sizeof(ZeroCCSectionHeader));
    uint32_t text_offset = header_size;
    uint32_t data_offset = text_offset + (uint32_t)text_size;
    uint32_t rdata_offset = data_offset + (uint32_t)data_size;

    ZeroCCSectionHeader sec[3];
    memset(sec, 0, sizeof(sec));

    /* .text */
    memcpy(sec[0].name, ".text\0\0\0", 8);
    sec[0].size_of_raw_data = (uint32_t)text_size;
    sec[0].pointer_to_raw_data = (text_size > 0) ? text_offset : 0;
    sec[0].characteristics = ZERO_CC_IMAGE_SCN_CNT_CODE |
                             ZERO_CC_IMAGE_SCN_MEM_EXECUTE |
                             ZERO_CC_IMAGE_SCN_MEM_READ;

    /* .data */
    memcpy(sec[1].name, ".data\0\0\0", 8);
    sec[1].size_of_raw_data = (uint32_t)data_size;
    sec[1].pointer_to_raw_data = (data_size > 0) ? data_offset : 0;
    sec[1].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                             ZERO_CC_IMAGE_SCN_MEM_READ |
                             ZERO_CC_IMAGE_SCN_MEM_WRITE;

    /* .rdata */
    memcpy(sec[2].name, ".rdata\0\0", 8);
    sec[2].size_of_raw_data = (uint32_t)rodata_size;
    sec[2].pointer_to_raw_data = (rodata_size > 0) ? rdata_offset : 0;
    sec[2].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA |
                             ZERO_CC_IMAGE_SCN_MEM_READ;

    fwrite(&hdr, 1, sizeof(hdr), f);
    fwrite(sec, 1, sizeof(sec), f);

    if (text && text_size > 0) fwrite(text, 1, text_size, f);
    if (data && data_size > 0) fwrite(data, 1, data_size, f);
    if (rodata && rodata_size > 0) fwrite(rodata, 1, rodata_size, f);

    fclose(f);
    return true;
}

/* ========================================================================= */
/* Windows PE/COFF Multi-TU Relocatable Object Linker (Sprint 259)           */
/* ========================================================================= */

typedef struct {
    char name[128];
    int sec_type; /* 1 = .text, 2 = .rdata, 3 = .data, 4 = .bss */
    uint32_t offset;
    uint32_t rva;
    bool is_defined;
} PeLinkSym;

typedef struct {
    char name[128];
    char dll[64];
    uint32_t iat_rva;
    uint32_t ilt_rva;
    uint32_t hint_name_rva;
    uint32_t hint_name_offset;
    uint32_t stub_rva;
    uint32_t stub_text_offset;
} PeLinkImport;

typedef struct {
    char name[64];
    size_t first_imp;
    size_t imp_count;
    uint32_t desc_rva;
    uint32_t dll_name_rva;
    uint32_t dll_name_offset;
    uint32_t ilt_rva;
    uint32_t ilt_offset;
    uint32_t iat_rva;
    uint32_t iat_offset;
} PeLinkDll;

bool zero_cc_pe_link_objects(const char *filename,
                             const char **obj_files,
                             size_t obj_count,
                             const ZeroCCPeOptions *opts)
{
    if (!filename || !obj_files || obj_count == 0) return false;

    ZeroCCCoffParsedObject *objs = (ZeroCCCoffParsedObject *)calloc(obj_count, sizeof(ZeroCCCoffParsedObject));
    if (!objs) return false;

    char err[256];
    for (size_t i = 0; i < obj_count; i++) {
        if (!zero_cc_coff_read_object_file(obj_files[i], &objs[i], err, sizeof(err))) {
            fprintf(stderr, "zerocc: error reading COFF object '%s': %s\n", obj_files[i], err);
            for (size_t k = 0; k < i; k++) zero_cc_coff_parsed_object_free(&objs[k]);
            free(objs);
            return false;
        }
    }

    bool is_dll = (opts && opts->is_dll);
    bool is_gui = (opts && opts->is_gui);
    /* Merge input .pdata/.xdata unwind tables unless refused
     * (-fno-seh/-fno-unwind-tables at link time drops them). */
    bool want_seh = (opts && opts->emit_seh);
    size_t stub_size = is_dll ? 16 : PE_ARGV_STUB_RESERVE + 32;

    if (want_seh) {
        for (size_t i = 0; i < obj_count; i++) {
            const ZeroCCCoffSectParsed *sp = zero_cc_coff_find_section(&objs[i], ".pdata");
            if (sp && sp->size_of_raw_data % sizeof(ZeroCCRuntimeFunction) != 0) {
                fprintf(stderr, "zerocc: malformed .pdata in '%s': size %u is not a "
                                "multiple of %zu\n", obj_files[i], sp->size_of_raw_data,
                        sizeof(ZeroCCRuntimeFunction));
                for (size_t k = 0; k < obj_count; k++) zero_cc_coff_parsed_object_free(&objs[k]);
                free(objs);
                return false;
            }
        }
    }

    uint8_t **sec_live = (uint8_t **)calloc(obj_count, sizeof(uint8_t *));
    for (size_t i = 0; i < obj_count; i++) {
        sec_live[i] = (uint8_t *)calloc(objs[i].section_count > 0 ? objs[i].section_count : 1, sizeof(uint8_t));
    }

    if (opts && opts->gc_sections) {
        typedef struct {
            size_t obj;
            size_t sec;
        } PeGcWorkItem;
        size_t q_cap = 256, q_head = 0, q_tail = 0;
        PeGcWorkItem *q = (PeGcWorkItem *)malloc(q_cap * sizeof(PeGcWorkItem));

        #define PE_GC_ENQUEUE(o_idx, s_idx) do { \
            size_t _oi = (o_idx); size_t _si = (s_idx); \
            if (_oi < obj_count && _si < objs[_oi].section_count) { \
                if (!sec_live[_oi][_si]) { \
                    sec_live[_oi][_si] = 1; \
                    if (q_tail >= q_cap) { \
                        q_cap *= 2; \
                        q = (PeGcWorkItem *)realloc(q, q_cap * sizeof(PeGcWorkItem)); \
                    } \
                    q[q_tail].obj = _oi; \
                    q[q_tail].sec = _si; \
                    q_tail++; \
                } \
            } \
        } while (0)

        /* Seed roots */
        for (size_t i = 0; i < obj_count; i++) {
            for (size_t s = 0; s < objs[i].symbol_count; s++) {
                ZeroCCCoffSymParsed *cs = &objs[i].symbols[s];
                if (cs->section_number > 0) {
                    size_t sidx = (size_t)(cs->section_number - 1);
                    bool is_root = false;
                    if (is_dll) {
                        if (cs->storage_class == 2) is_root = true;
                    } else {
                        if (strcmp(cs->name, "main") == 0 ||
                            strcmp(cs->name, "_main") == 0 ||
                            strcmp(cs->name, "WinMain") == 0 ||
                            strcmp(cs->name, "_start") == 0) {
                            is_root = true;
                        }
                    }
                    if (is_root) {
                        PE_GC_ENQUEUE(i, sidx);
                    }
                }
            }
        }

        /* Worklist propagation */
        while (q_head < q_tail) {
            PeGcWorkItem item = q[q_head++];
            const ZeroCCCoffSectParsed *sec = &objs[item.obj].sections[item.sec];
            for (size_t r = 0; r < sec->reloc_count; r++) {
                const ZeroCCCoffRelocParsed *rel = &sec->relocs[r];
                if (rel->symbol_index >= objs[item.obj].symbol_count) continue;
                const ZeroCCCoffSymParsed *cs = &objs[item.obj].symbols[rel->symbol_index];
                if (cs->section_number > 0) {
                    PE_GC_ENQUEUE(item.obj, (size_t)(cs->section_number - 1));
                } else if (cs->name[0] != '\0') {
                    for (size_t k = 0; k < obj_count; k++) {
                        for (size_t ks = 0; ks < objs[k].symbol_count; ks++) {
                            const ZeroCCCoffSymParsed *t = &objs[k].symbols[ks];
                            if (t->section_number > 0 && strcmp(t->name, cs->name) == 0) {
                                PE_GC_ENQUEUE(k, (size_t)(t->section_number - 1));
                                break;
                            }
                        }
                    }
                }
            }
        }
        free(q);
        #undef PE_GC_ENQUEUE
    } else {
        for (size_t i = 0; i < obj_count; i++) {
            for (size_t s = 0; s < objs[i].section_count; s++) {
                sec_live[i][s] = 1;
            }
        }
    }

    if (opts && opts->gc_sections) {
        /* Nothing relocates to .pdata, so the worklist never marks it.
         * Unwind info is live exactly when the code it describes is:
         * keeping a dead unit's entries would point into discarded
         * text, dropping a live unit's would break its stack walks. */
        for (size_t i = 0; i < obj_count; i++) {
            const ZeroCCCoffSectParsed *st = zero_cc_coff_find_section(&objs[i], ".text");
            bool text_live = st && sec_live[i][(size_t)(st - objs[i].sections)];
            for (size_t s = 0; s < objs[i].section_count; s++) {
                if (strcmp(objs[i].sections[s].name, ".pdata") == 0 ||
                    strcmp(objs[i].sections[s].name, ".xdata") == 0) {
                    sec_live[i][s] = (want_seh && text_live) ? 1 : 0;
                }
            }
        }
    }

    uint32_t *text_offs = (uint32_t *)calloc(obj_count, sizeof(uint32_t));
    uint32_t *rdata_offs = (uint32_t *)calloc(obj_count, sizeof(uint32_t));
    uint32_t *data_offs = (uint32_t *)calloc(obj_count, sizeof(uint32_t));
    uint32_t *bss_offs = (uint32_t *)calloc(obj_count, sizeof(uint32_t));
    uint32_t *pdata_offs = (uint32_t *)calloc(obj_count, sizeof(uint32_t));
    uint32_t *xdata_offs = (uint32_t *)calloc(obj_count, sizeof(uint32_t));

    uint32_t total_text_size = (uint32_t)stub_size;
    uint32_t total_rdata_size = 0;
    uint32_t total_data_size = 0;
    uint32_t total_bss_size = 0;
    uint32_t total_pdata_size = 0;
    uint32_t total_xdata_size = 0;

    for (size_t i = 0; i < obj_count; i++) {
        const ZeroCCCoffSectParsed *st = zero_cc_coff_find_section(&objs[i], ".text");
        size_t st_idx = st ? (size_t)(st - objs[i].sections) : 0;
        if (st && st->size_of_raw_data > 0 && sec_live[i][st_idx]) {
            total_text_size = pe_align_up(total_text_size, 16);
            text_offs[i] = total_text_size;
            total_text_size += st->size_of_raw_data;
        } else if (st && st->size_of_raw_data > 0 && opts && opts->print_gc_sections && !sec_live[i][st_idx]) {
            printf("zerocc: [gc-sections] discarding section '.text' from '%s'\n", objs[i].name);
        }

        const ZeroCCCoffSectParsed *sr = zero_cc_coff_find_section(&objs[i], ".rdata");
        size_t sr_idx = sr ? (size_t)(sr - objs[i].sections) : 0;
        if (sr && sr->size_of_raw_data > 0 && sec_live[i][sr_idx]) {
            total_rdata_size = pe_align_up(total_rdata_size, 16);
            rdata_offs[i] = total_rdata_size;
            total_rdata_size += sr->size_of_raw_data;
        } else if (sr && sr->size_of_raw_data > 0 && opts && opts->print_gc_sections && !sec_live[i][sr_idx]) {
            printf("zerocc: [gc-sections] discarding section '.rdata' from '%s'\n", objs[i].name);
        }

        const ZeroCCCoffSectParsed *sd = zero_cc_coff_find_section(&objs[i], ".data");
        size_t sd_idx = sd ? (size_t)(sd - objs[i].sections) : 0;
        if (sd && sd->size_of_raw_data > 0 && sec_live[i][sd_idx]) {
            total_data_size = pe_align_up(total_data_size, 16);
            data_offs[i] = total_data_size;
            total_data_size += sd->size_of_raw_data;
        } else if (sd && sd->size_of_raw_data > 0 && opts && opts->print_gc_sections && !sec_live[i][sd_idx]) {
            printf("zerocc: [gc-sections] discarding section '.data' from '%s'\n", objs[i].name);
        }

        const ZeroCCCoffSectParsed *sb = zero_cc_coff_find_section(&objs[i], ".bss");
        size_t sb_idx = sb ? (size_t)(sb - objs[i].sections) : 0;
        if (sb && sb->size_of_raw_data > 0 && sec_live[i][sb_idx]) {
            total_bss_size = pe_align_up(total_bss_size, 16);
            bss_offs[i] = total_bss_size;
            total_bss_size += sb->size_of_raw_data;
        } else if (sb && sb->size_of_raw_data > 0 && opts && opts->print_gc_sections && !sec_live[i][sb_idx]) {
            printf("zerocc: [gc-sections] discarding section '.bss' from '%s'\n", objs[i].name);
        }

        if (want_seh) {
            /* DWORD alignment preserves each unit's UNWIND_INFO
             * alignment and keeps RUNTIME_FUNCTION entries whole. */
            const ZeroCCCoffSectParsed *sp = zero_cc_coff_find_section(&objs[i], ".pdata");
            size_t sp_idx = sp ? (size_t)(sp - objs[i].sections) : 0;
            if (sp && sp->size_of_raw_data > 0 && sec_live[i][sp_idx]) {
                total_pdata_size = pe_align_up(total_pdata_size, 4);
                pdata_offs[i] = total_pdata_size;
                total_pdata_size += sp->size_of_raw_data;
            }
            const ZeroCCCoffSectParsed *sx = zero_cc_coff_find_section(&objs[i], ".xdata");
            size_t sx_idx = sx ? (size_t)(sx - objs[i].sections) : 0;
            if (sx && sx->size_of_raw_data > 0 && sec_live[i][sx_idx]) {
                total_xdata_size = pe_align_up(total_xdata_size, 4);
                xdata_offs[i] = total_xdata_size;
                total_xdata_size += sx->size_of_raw_data;
            }
        }
    }
    bool has_unwind = want_seh && total_pdata_size > 0;

    #define MAX_PE_SYMS 8192
    PeLinkSym *syms = (PeLinkSym *)calloc(MAX_PE_SYMS, sizeof(PeLinkSym));
    size_t sym_count = 0;

    for (size_t i = 0; i < obj_count; i++) {
        for (size_t s = 0; s < objs[i].symbol_count; s++) {
            ZeroCCCoffSymParsed *cs = &objs[i].symbols[s];
            if (cs->section_number > 0 && cs->name[0] != '\0' &&
                cs->storage_class != ZERO_CC_IMAGE_SYM_CLASS_STATIC) {
                int16_t sidx = cs->section_number - 1;
                if (sidx >= 0 && (size_t)sidx < objs[i].section_count) {
                    const char *sname = objs[i].sections[sidx].name;
                    int sec_type = 0;
                    uint32_t sym_offset = 0;
                    if (strcmp(sname, ".text") == 0) {
                        sec_type = 1;
                        sym_offset = text_offs[i] + cs->value;
                    } else if (strcmp(sname, ".rdata") == 0) {
                        sec_type = 2;
                        sym_offset = rdata_offs[i] + cs->value;
                    } else if (strcmp(sname, ".data") == 0) {
                        sec_type = 3;
                        sym_offset = data_offs[i] + cs->value;
                    } else if (strcmp(sname, ".bss") == 0) {
                        sec_type = 4;
                        sym_offset = bss_offs[i] + cs->value;
                    }
                    if (sec_live[i][sidx] && sec_type > 0 && sym_count < MAX_PE_SYMS) {
                        bool exists = false;
                        for (size_t k = 0; k < sym_count; k++) {
                            if (strcmp(syms[k].name, cs->name) == 0) {
                                exists = true;
                                break;
                            }
                        }
                        if (!exists) {
                            strncpy(syms[sym_count].name, cs->name, sizeof(syms[sym_count].name) - 1);
                            syms[sym_count].sec_type = sec_type;
                            syms[sym_count].offset = sym_offset;
                            syms[sym_count].is_defined = true;
                            sym_count++;
                        }
                    }
                }
            }
        }
    }

    #define MAX_PE_IMPORTS 512
    PeLinkImport *imports = (PeLinkImport *)calloc(MAX_PE_IMPORTS, sizeof(PeLinkImport));
    size_t num_imports = 0;

    if (!is_dll) {
        strncpy(imports[num_imports].name, "ExitProcess", sizeof(imports[0].name) - 1);
        strncpy(imports[num_imports].dll, "KERNEL32.dll", sizeof(imports[0].dll) - 1);
        num_imports++;
        strncpy(imports[num_imports].name, "GetCommandLineA", sizeof(imports[0].name) - 1);
        strncpy(imports[num_imports++].dll, "KERNEL32.dll", sizeof(imports[0].dll) - 1);
    }

    for (size_t i = 0; i < obj_count; i++) {
        for (size_t s = 0; s < objs[i].section_count; s++) {
            ZeroCCCoffSectParsed *sec = &objs[i].sections[s];
            if (!sec_live[i][s]) continue;
            /* Dropped unwind tables must not pull in imports (a foreign
             * .xdata handler reference) for code that is not emitted. */
            if (!want_seh && (strcmp(sec->name, ".pdata") == 0 ||
                              strcmp(sec->name, ".xdata") == 0)) continue;
            for (size_t r = 0; r < sec->reloc_count; r++) {
                ZeroCCCoffRelocParsed *rel = &sec->relocs[r];
                if (rel->symbol_index >= objs[i].symbol_count) continue;
                ZeroCCCoffSymParsed *cs = &objs[i].symbols[rel->symbol_index];
                if (cs->section_number == 0 && cs->name[0] != '\0') {
                    const char *target = cs->name;
                    if (strncmp(target, "__imp_", 6) == 0) target += 6;
                    bool found = false;
                    for (size_t k = 0; k < sym_count; k++) {
                        if (strcmp(syms[k].name, target) == 0) {
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        bool already = false;
                        for (size_t m = 0; m < num_imports; m++) {
                            if (strcmp(imports[m].name, target) == 0) {
                                already = true;
                                break;
                            }
                        }
                        if (!already && num_imports < MAX_PE_IMPORTS) {
                            strncpy(imports[num_imports].name, target, sizeof(imports[0].name) - 1);
                            strncpy(imports[num_imports].dll, pe_classify_symbol_dll(target),
                                    sizeof(imports[0].dll) - 1);
                            num_imports++;
                        }
                    }
                }
            }
        }
    }

    uint32_t file_align = ZERO_CC_PE_FILE_ALIGNMENT;
    uint32_t sec_align = ZERO_CC_PE_SECTION_ALIGNMENT;
    uint32_t text_rva = sec_align;

    /* Assign import stubs in .text */
    for (size_t m = 0; m < num_imports; m++) {
        total_text_size = pe_align_up(total_text_size, 16);
        imports[m].stub_text_offset = total_text_size;
        imports[m].stub_rva = text_rva + total_text_size;
        total_text_size += 16;
    }

    uint32_t text_raw_size = pe_align_up(total_text_size, file_align);
    uint32_t text_virt_size = pe_align_up(total_text_size, sec_align);

    uint32_t rdata_rva = text_rva + text_virt_size;
    uint32_t rdata_raw_size = pe_align_up(total_rdata_size, file_align);
    uint32_t rdata_virt_size = pe_align_up(total_rdata_size > 0 ? total_rdata_size : 1, sec_align);

    uint32_t data_rva = rdata_rva + rdata_virt_size;
    uint32_t data_raw_size = pe_align_up(total_data_size, file_align);
    uint32_t total_data_virt = total_data_size + total_bss_size;
    uint32_t data_virt_size = pe_align_up(total_data_virt > 0 ? total_data_virt : 1, sec_align);

    uint32_t pdata_rva = data_rva + data_virt_size;
    uint32_t pdata_raw_size = has_unwind ? pe_align_up(total_pdata_size, file_align) : 0;
    uint32_t pdata_virt_size = has_unwind ? pe_align_up(total_pdata_size, sec_align) : 0;
    uint32_t xdata_rva = pdata_rva + pdata_virt_size;
    uint32_t xdata_raw_size = has_unwind ? pe_align_up(total_xdata_size, file_align) : 0;
    uint32_t xdata_virt_size = has_unwind ? pe_align_up(total_xdata_size, sec_align) : 0;

    uint32_t idata_rva = xdata_rva + xdata_virt_size;

    /* Update RVAs in syms */
    for (size_t s = 0; s < sym_count; s++) {
        if (syms[s].sec_type == 1) syms[s].rva = text_rva + syms[s].offset;
        else if (syms[s].sec_type == 2) syms[s].rva = rdata_rva + syms[s].offset;
        else if (syms[s].sec_type == 3) syms[s].rva = data_rva + syms[s].offset;
        else if (syms[s].sec_type == 4) syms[s].rva = data_rva + total_data_size + syms[s].offset;
    }

    /* Group imports by DLL */
    #define MAX_PE_DLLS 16
    PeLinkDll dlls[MAX_PE_DLLS];
    size_t num_dlls = 0;

    PeLinkImport sorted_imports[MAX_PE_IMPORTS];
    size_t sorted_count = 0;

    for (size_t m = 0; m < num_imports; m++) {
        const char *dname = imports[m].dll;
        bool dll_seen = false;
        for (size_t d = 0; d < num_dlls; d++) {
            if (strcmp(dlls[d].name, dname) == 0) {
                dll_seen = true;
                break;
            }
        }
        if (!dll_seen && num_dlls < MAX_PE_DLLS) {
            strncpy(dlls[num_dlls].name, dname, sizeof(dlls[0].name) - 1);
            num_dlls++;
        }
    }

    for (size_t d = 0; d < num_dlls; d++) {
        dlls[d].first_imp = sorted_count;
        dlls[d].imp_count = 0;
        for (size_t m = 0; m < num_imports; m++) {
            if (strcmp(imports[m].dll, dlls[d].name) == 0) {
                sorted_imports[sorted_count] = imports[m];
                sorted_count++;
                dlls[d].imp_count++;
            }
        }
    }
    for (size_t m = 0; m < sorted_count; m++) {
        imports[m] = sorted_imports[m];
    }

    /* Calculate layout of .idata */
    uint32_t cur_idata = (uint32_t)((num_dlls + 1) * sizeof(ZeroCCImportDescriptor));
    for (size_t d = 0; d < num_dlls; d++) {
        dlls[d].ilt_offset = cur_idata;
        cur_idata += (uint32_t)((dlls[d].imp_count + 1) * 8);
        dlls[d].iat_offset = cur_idata;
        cur_idata += (uint32_t)((dlls[d].imp_count + 1) * 8);
    }
    for (size_t m = 0; m < num_imports; m++) {
        imports[m].hint_name_offset = cur_idata;
        uint32_t hn_len = 2 + (uint32_t)strlen(imports[m].name) + 1;
        if (hn_len & 1) hn_len++;
        cur_idata += hn_len;
    }
    for (size_t d = 0; d < num_dlls; d++) {
        dlls[d].dll_name_offset = cur_idata;
        cur_idata += (uint32_t)strlen(dlls[d].name) + 1;
    }

    uint32_t idata_raw_size = pe_align_up(cur_idata, file_align);
    uint32_t idata_virt_size = pe_align_up(cur_idata, sec_align);

    for (size_t d = 0; d < num_dlls; d++) {
        dlls[d].desc_rva = idata_rva + (uint32_t)(d * sizeof(ZeroCCImportDescriptor));
        dlls[d].ilt_rva = idata_rva + dlls[d].ilt_offset;
        dlls[d].iat_rva = idata_rva + dlls[d].iat_offset;
        dlls[d].dll_name_rva = idata_rva + dlls[d].dll_name_offset;
        for (size_t k = 0; k < dlls[d].imp_count; k++) {
            size_t m = dlls[d].first_imp + k;
            imports[m].hint_name_rva = idata_rva + imports[m].hint_name_offset;
            imports[m].ilt_rva = dlls[d].ilt_rva + (uint32_t)(k * 8);
            imports[m].iat_rva = dlls[d].iat_rva + (uint32_t)(k * 8);
        }
    }

    /* Allocate section buffers */
    uint8_t *merged_text = (uint8_t *)calloc(1, text_raw_size > 0 ? text_raw_size : 16);
    uint8_t *merged_rdata = (uint8_t *)calloc(1, rdata_raw_size > 0 ? rdata_raw_size : 16);
    uint8_t *merged_data = (uint8_t *)calloc(1, data_raw_size > 0 ? data_raw_size : 16);
    /* Alignment gaps between units are NOPs, not zeros: linear
     * disassembly (and any fall-through) stays in sync with the
     * function boundaries .pdata records. */
    if (merged_text) memset(merged_text, 0x90, text_raw_size);
    uint8_t *merged_pdata = (uint8_t *)calloc(1, pdata_raw_size > 0 ? pdata_raw_size : 16);
    uint8_t *merged_xdata = (uint8_t *)calloc(1, xdata_raw_size > 0 ? xdata_raw_size : 16);
    uint8_t *idata_buf = (uint8_t *)calloc(1, idata_raw_size > 0 ? idata_raw_size : 512);

    /* Copy object payloads */
    for (size_t i = 0; i < obj_count; i++) {
        const ZeroCCCoffSectParsed *st = zero_cc_coff_find_section(&objs[i], ".text");
        size_t st_idx = st ? (size_t)(st - objs[i].sections) : 0;
        if (st && st->size_of_raw_data > 0 && st->data && sec_live[i][st_idx]) {
            memcpy(merged_text + text_offs[i], st->data, st->size_of_raw_data);
        }
        const ZeroCCCoffSectParsed *sr = zero_cc_coff_find_section(&objs[i], ".rdata");
        size_t sr_idx = sr ? (size_t)(sr - objs[i].sections) : 0;
        if (sr && sr->size_of_raw_data > 0 && sr->data && sec_live[i][sr_idx]) {
            memcpy(merged_rdata + rdata_offs[i], sr->data, sr->size_of_raw_data);
        }
        const ZeroCCCoffSectParsed *sd = zero_cc_coff_find_section(&objs[i], ".data");
        size_t sd_idx = sd ? (size_t)(sd - objs[i].sections) : 0;
        if (sd && sd->size_of_raw_data > 0 && sd->data && sec_live[i][sd_idx]) {
            memcpy(merged_data + data_offs[i], sd->data, sd->size_of_raw_data);
        }
        if (has_unwind) {
            const ZeroCCCoffSectParsed *sp = zero_cc_coff_find_section(&objs[i], ".pdata");
            size_t sp_idx = sp ? (size_t)(sp - objs[i].sections) : 0;
            if (sp && sp->size_of_raw_data > 0 && sp->data && sec_live[i][sp_idx]) {
                memcpy(merged_pdata + pdata_offs[i], sp->data, sp->size_of_raw_data);
            }
            const ZeroCCCoffSectParsed *sx = zero_cc_coff_find_section(&objs[i], ".xdata");
            size_t sx_idx = sx ? (size_t)(sx - objs[i].sections) : 0;
            if (sx && sx->size_of_raw_data > 0 && sx->data && sec_live[i][sx_idx]) {
                memcpy(merged_xdata + xdata_offs[i], sx->data, sx->size_of_raw_data);
            }
        }
    }

    /* Build .idata */
    for (size_t d = 0; d < num_dlls; d++) {
        ZeroCCImportDescriptor *desc = (ZeroCCImportDescriptor *)(idata_buf + d * sizeof(ZeroCCImportDescriptor));
        desc->original_first_thunk = dlls[d].ilt_rva;
        desc->time_date_stamp = 0;
        desc->forwarder_chain = 0;
        desc->name_rva = dlls[d].dll_name_rva;
        desc->first_thunk = dlls[d].iat_rva;

        for (size_t k = 0; k < dlls[d].imp_count; k++) {
            size_t m = dlls[d].first_imp + k;
            uint64_t val = (uint64_t)imports[m].hint_name_rva;
            memcpy(idata_buf + dlls[d].ilt_offset + k * 8, &val, 8);
            memcpy(idata_buf + dlls[d].iat_offset + k * 8, &val, 8);
        }
        memcpy(idata_buf + dlls[d].dll_name_offset, dlls[d].name, strlen(dlls[d].name) + 1);
    }
    for (size_t m = 0; m < num_imports; m++) {
        uint16_t hint = 0;
        memcpy(idata_buf + imports[m].hint_name_offset, &hint, 2);
        memcpy(idata_buf + imports[m].hint_name_offset + 2, imports[m].name, strlen(imports[m].name) + 1);
    }

    /* Build import jump stubs */
    for (size_t m = 0; m < num_imports; m++) {
        uint8_t *st = merged_text + imports[m].stub_text_offset;
        st[0] = 0xFF;
        st[1] = 0x25;
        int32_t disp = (int32_t)(imports[m].iat_rva - (imports[m].stub_rva + 6));
        memcpy(st + 2, &disp, 4);
        for (size_t p = 6; p < 16; p++) st[p] = 0x90;
    }

    /* Build CRT entry stub */
    if (is_dll) {
        merged_text[0] = 0xB8; merged_text[1] = 0x01;
        merged_text[2] = 0x00; merged_text[3] = 0x00;
        merged_text[4] = 0x00; merged_text[5] = 0xC3;
        for (size_t p = 6; p < stub_size; p++) merged_text[p] = 0x90;
    } else {
        uint32_t main_rva = text_rva + (uint32_t)stub_size;
        bool entry_is_main = false;
        for (size_t s = 0; s < sym_count; s++) {
            if (strcmp(syms[s].name, "main") == 0 || strcmp(syms[s].name, "_main") == 0 ||
                strcmp(syms[s].name, "WinMain") == 0) {
                main_rva = syms[s].rva;
                entry_is_main = strcmp(syms[s].name, "WinMain") != 0;
                break;
            }
        }
        uint32_t exit_iat_rva = idata_rva, getcmd_iat_rva = idata_rva;
        for (size_t m = 0; m < num_imports; m++) {
            if (strcmp(imports[m].name, "ExitProcess") == 0) exit_iat_rva = imports[m].iat_rva;
            if (strcmp(imports[m].name, "GetCommandLineA") == 0) getcmd_iat_rva = imports[m].iat_rva;
        }
        size_t at = 0;
        if (entry_is_main) {
            at = pe_emit_argv_parse(merged_text, 0, text_rva, getcmd_iat_rva);
            at = pe_emit_argv_regs(merged_text, at);
        } else { merged_text[at++] = 0x48; merged_text[at++] = 0x83; merged_text[at++] = 0xEC; merged_text[at++] = 0x28; }
        at = pe_emit_entry_tail(merged_text, at, text_rva, main_rva, exit_iat_rva);
        for (size_t p = at; p < stub_size; p++) merged_text[p] = 0x90;
    }

    /* Apply Relocations */
    for (size_t i = 0; i < obj_count; i++) {
        for (size_t s = 0; s < objs[i].section_count; s++) {
            ZeroCCCoffSectParsed *sec = &objs[i].sections[s];
            if (!sec_live[i][s]) continue;
            if (sec->reloc_count == 0) continue;

            uint8_t *sec_buf = NULL;
            uint32_t sec_base_rva = 0;
            if (strcmp(sec->name, ".text") == 0) {
                sec_buf = merged_text + text_offs[i];
                sec_base_rva = text_rva + text_offs[i];
            } else if (strcmp(sec->name, ".data") == 0) {
                sec_buf = merged_data + data_offs[i];
                sec_base_rva = data_rva + data_offs[i];
            } else if (has_unwind && strcmp(sec->name, ".pdata") == 0) {
                /* ADDR32NB fields become image RVAs of the function and
                 * its UNWIND_INFO, wherever the merge placed them. */
                sec_buf = merged_pdata + pdata_offs[i];
                sec_base_rva = pdata_rva + pdata_offs[i];
            } else if (has_unwind && strcmp(sec->name, ".xdata") == 0) {
                sec_buf = merged_xdata + xdata_offs[i];
                sec_base_rva = xdata_rva + xdata_offs[i];
            } else {
                continue;
            }

            for (size_t r = 0; r < sec->reloc_count; r++) {
                ZeroCCCoffRelocParsed *rel = &sec->relocs[r];
                if (rel->virtual_address >= sec->size_of_raw_data) continue;
                uint8_t *patch_loc = sec_buf + rel->virtual_address;
                uint32_t src_rva = sec_base_rva + rel->virtual_address;

                if (rel->symbol_index >= objs[i].symbol_count) continue;
                ZeroCCCoffSymParsed *cs = &objs[i].symbols[rel->symbol_index];
                uint32_t tgt_rva = 0;

                if (cs->section_number > 0) {
                    int16_t sidx = cs->section_number - 1;
                    if (sidx >= 0 && (size_t)sidx < objs[i].section_count) {
                        const char *sn = objs[i].sections[sidx].name;
                        if (strcmp(sn, ".text") == 0) tgt_rva = text_rva + text_offs[i] + cs->value;
                        else if (strcmp(sn, ".rdata") == 0) tgt_rva = rdata_rva + rdata_offs[i] + cs->value;
                        else if (strcmp(sn, ".data") == 0) tgt_rva = data_rva + data_offs[i] + cs->value;
                        else if (strcmp(sn, ".bss") == 0) tgt_rva = data_rva + total_data_size + bss_offs[i] + cs->value;
                        else if (strcmp(sn, ".pdata") == 0) tgt_rva = pdata_rva + pdata_offs[i] + cs->value;
                        else if (strcmp(sn, ".xdata") == 0) tgt_rva = xdata_rva + xdata_offs[i] + cs->value;
                    }
                } else {
                    bool found = false;
                    for (size_t k = 0; k < sym_count; k++) {
                        if (strcmp(syms[k].name, cs->name) == 0) {
                            tgt_rva = syms[k].rva;
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        const char *iname = cs->name;
                        bool is_imp_sym = false;
                        if (strncmp(iname, "__imp_", 6) == 0) {
                            iname += 6;
                            is_imp_sym = true;
                        }
                        for (size_t m = 0; m < num_imports; m++) {
                            if (strcmp(imports[m].name, iname) == 0) {
                                tgt_rva = is_imp_sym ? imports[m].iat_rva : imports[m].stub_rva;
                                found = true;
                                break;
                            }
                        }
                    }
                    if (!found) {
                        fprintf(stderr, "zerocc: undefined reference to '%s' in '%s'\n", cs->name, obj_files[i]);
                    }
                }

                if (rel->type == ZERO_CC_IMAGE_REL_AMD64_REL32) {
                    int32_t addend = 0;
                    memcpy(&addend, patch_loc, 4);
                    int32_t disp = (int32_t)(tgt_rva + addend - (src_rva + 4));
                    memcpy(patch_loc, &disp, 4);
                } else if (rel->type == ZERO_CC_IMAGE_REL_AMD64_ADDR64) {
                    int64_t addend = 0;
                    memcpy(&addend, patch_loc, 8);
                    uint64_t va = ZERO_CC_PE_DEFAULT_IMAGE_BASE + tgt_rva + (uint64_t)addend;
                    memcpy(patch_loc, &va, 8);
                } else if (rel->type == ZERO_CC_IMAGE_REL_AMD64_ADDR32NB) {
                    int32_t addend = 0;
                    memcpy(&addend, patch_loc, 4);
                    uint32_t rva = tgt_rva + (uint32_t)addend;
                    memcpy(patch_loc, &rva, 4);
                } else if (rel->type == ZERO_CC_IMAGE_REL_AMD64_ADDR32) {
                    int32_t addend = 0;
                    memcpy(&addend, patch_loc, 4);
                    uint32_t va = (uint32_t)(ZERO_CC_PE_DEFAULT_IMAGE_BASE + tgt_rva + addend);
                    memcpy(patch_loc, &va, 4);
                }
            }
        }
    }

    if (has_unwind) {
        /* The unwinder binary-searches .pdata, so the merged table is
         * sorted by function address and every entry is checked
         * against the sections it now points into.  A table that
         * fails this is refused, not published as the exception
         * directory.  Chained entries (UNW_FLAG_CHAININFO) point
         * their unwind field at another RUNTIME_FUNCTION in .pdata
         * instead of an UNWIND_INFO in .xdata, so both ranges pass. */
        size_t entry_count = total_pdata_size / sizeof(ZeroCCRuntimeFunction);
        ZeroCCRuntimeFunction *entries = (ZeroCCRuntimeFunction *)merged_pdata;
        qsort(entries, entry_count, sizeof(*entries), zc_pe_compare_runtime_functions);
        bool unwind_ok = true;
        uint32_t prev_end = 0;
        for (size_t i = 0; i < entry_count && unwind_ok; i++) {
            const ZeroCCRuntimeFunction *e = &entries[i];
            bool in_text = e->begin_address >= text_rva &&
                           e->end_address > e->begin_address &&
                           e->end_address <= text_rva + total_text_size;
            bool in_xdata = e->unwind_info_address >= xdata_rva &&
                            e->unwind_info_address < xdata_rva + total_xdata_size;
            bool in_pdata = e->unwind_info_address >= pdata_rva &&
                            e->unwind_info_address < pdata_rva + total_pdata_size;
            unwind_ok = in_text && (in_xdata || in_pdata) &&
                        e->begin_address >= prev_end &&
                        e->unwind_info_address % 4 == 0;
            prev_end = e->end_address;
        }
        if (!unwind_ok) {
            fprintf(stderr, "zerocc: invalid merged .pdata unwind table for '%s'\n", filename);
            free(merged_text); free(merged_rdata); free(merged_data);
            free(merged_pdata); free(merged_xdata); free(idata_buf);
            free(syms); free(imports);
            free(text_offs); free(rdata_offs); free(data_offs); free(bss_offs);
            free(pdata_offs); free(xdata_offs);
            for (size_t k = 0; k < obj_count; k++) {
                zero_cc_coff_parsed_object_free(&objs[k]);
                free(sec_live[k]);
            }
            free(sec_live);
            free(objs);
            return false;
        }
    }

    /* Write headers & sections to output file */
    FILE *f = fopen(filename, "wb");
    if (!f) {
        free(merged_text); free(merged_rdata); free(merged_data);
        free(merged_pdata); free(merged_xdata); free(idata_buf);
        free(syms); free(imports);
        free(text_offs); free(rdata_offs); free(data_offs); free(bss_offs);
        free(pdata_offs); free(xdata_offs);
        for (size_t k = 0; k < obj_count; k++) {
            zero_cc_coff_parsed_object_free(&objs[k]);
            free(sec_live[k]);
        }
        free(sec_live);
        free(objs);
        return false;
    }

    uint16_t num_sections = has_unwind ? 6 : 4;
    uint32_t raw_headers_size = (uint32_t)(sizeof(ZeroCCDosHeader) + 64 + 4 +
                                           sizeof(ZeroCCCoffFileHeader) +
                                           sizeof(ZeroCCOptionalHeader64) +
                                           num_sections * sizeof(ZeroCCSectionHeader));
    uint32_t headers_size_aligned = pe_align_up(raw_headers_size, file_align);

    uint32_t text_raw_off = headers_size_aligned;
    uint32_t rdata_raw_off = text_raw_off + text_raw_size;
    uint32_t data_raw_off = rdata_raw_off + rdata_raw_size;
    uint32_t pdata_raw_off = data_raw_off + data_raw_size;
    uint32_t xdata_raw_off = pdata_raw_off + pdata_raw_size;
    uint32_t idata_raw_off = xdata_raw_off + xdata_raw_size;

    ZeroCCDosHeader dos;
    memset(&dos, 0, sizeof(dos));
    dos.e_magic = ZERO_CC_PE_DOS_MAGIC;
    dos.e_cblp = 0x90;
    dos.e_cp = 0x03;
    dos.e_cparhdr = 0x04;
    dos.e_maxalloc = 0xFFFF;
    dos.e_sp = 0xB8;
    dos.e_lfarlc = 0x40;
    dos.e_lfanew = (uint32_t)(sizeof(ZeroCCDosHeader) + 64);

    uint8_t dos_stub[64] = {
        0x0e, 0x1f, 0xba, 0x0e, 0x00, 0xb4, 0x09, 0xcd, 0x21, 0xb8, 0x01, 0x4c, 0xcd, 0x21,
        'T', 'h', 'i', 's', ' ', 'p', 'r', 'o', 'g', 'r', 'a', 'm', ' ', 'c', 'a', 'n', 'n',
        'o', 't', ' ', 'b', 'e', ' ', 'r', 'u', 'n', ' ', 'i', 'n', ' ', 'D', 'O', 'S', ' ',
        'm', 'o', 'd', 'e', '.', '\r', '\r', '\n', '$', 0, 0, 0, 0, 0, 0, 0
    };

    uint32_t pe_sig = ZERO_CC_PE_SIGNATURE;

    ZeroCCCoffFileHeader coff;
    memset(&coff, 0, sizeof(coff));
    coff.machine = ZERO_CC_IMAGE_FILE_MACHINE_AMD64;
    coff.number_of_sections = num_sections;
    coff.time_date_stamp = (uint32_t)time(NULL);
    coff.size_of_optional_header = (uint16_t)sizeof(ZeroCCOptionalHeader64);
    coff.characteristics = ZERO_CC_IMAGE_FILE_EXECUTABLE_IMAGE | ZERO_CC_IMAGE_FILE_LARGE_ADDRESS_AWARE;
    if (is_dll) coff.characteristics |= ZERO_CC_IMAGE_FILE_DLL;

    ZeroCCOptionalHeader64 opt;
    memset(&opt, 0, sizeof(opt));
    opt.magic = ZERO_CC_PE32PLUS_MAGIC;
    opt.major_linker_version = 1;
    opt.minor_linker_version = 0;
    opt.size_of_code = text_raw_size;
    opt.size_of_initialized_data = rdata_raw_size + data_raw_size +
                                   pdata_raw_size + xdata_raw_size + idata_raw_size;
    opt.size_of_uninitialized_data = (uint32_t)pe_align_up(total_bss_size, file_align);
    opt.address_of_entry_point = text_rva;
    opt.base_of_code = text_rva;
    opt.image_base = ZERO_CC_PE_DEFAULT_IMAGE_BASE;
    opt.section_alignment = sec_align;
    opt.file_alignment = file_align;
    opt.major_operating_system_version = 6;
    opt.minor_operating_system_version = 0;
    opt.major_image_version = 0;
    opt.minor_image_version = 0;
    opt.major_subsystem_version = 6;
    opt.minor_subsystem_version = 0;
    opt.size_of_image = idata_rva + idata_virt_size;
    opt.size_of_headers = headers_size_aligned;
    opt.subsystem = is_gui ? ZERO_CC_IMAGE_SUBSYSTEM_WINDOWS_GUI : ZERO_CC_IMAGE_SUBSYSTEM_WINDOWS_CUI;
    opt.dll_characteristics = 0x8160;
    opt.size_of_stack_reserve = 0x100000;
    opt.size_of_stack_commit  = 0x10000;
    opt.size_of_heap_reserve  = 0x100000;
    opt.size_of_heap_commit   = 0x1000;
    opt.number_of_rva_and_sizes = 16;

    if (has_unwind) {
        opt.data_directory[ZERO_CC_IMAGE_DIRECTORY_ENTRY_EXCEPTION].virtual_address = pdata_rva;
        opt.data_directory[ZERO_CC_IMAGE_DIRECTORY_ENTRY_EXCEPTION].size = total_pdata_size;
    }

    if (num_dlls > 0) {
        opt.data_directory[ZERO_CC_IMAGE_DIRECTORY_ENTRY_IMPORT].virtual_address = idata_rva;
        opt.data_directory[ZERO_CC_IMAGE_DIRECTORY_ENTRY_IMPORT].size = (uint32_t)((num_dlls + 1) * sizeof(ZeroCCImportDescriptor));

        opt.data_directory[ZERO_CC_IMAGE_DIRECTORY_ENTRY_IAT].virtual_address = dlls[0].iat_rva;
        uint32_t total_iat_len = (dlls[num_dlls - 1].iat_rva + (uint32_t)((dlls[num_dlls - 1].imp_count + 1) * 8)) - dlls[0].iat_rva;
        opt.data_directory[ZERO_CC_IMAGE_DIRECTORY_ENTRY_IAT].size = total_iat_len;
    }

    ZeroCCSectionHeader sec[6];
    memset(sec, 0, sizeof(sec));
    size_t sec_idx = 3; /* after .text, .rdata, .data */

    /* 1. .text */
    memcpy(sec[0].name, ".text\0\0\0", 8);
    sec[0].virtual_size = total_text_size;
    sec[0].virtual_address = text_rva;
    sec[0].size_of_raw_data = text_raw_size;
    sec[0].pointer_to_raw_data = text_raw_off;
    sec[0].characteristics = ZERO_CC_IMAGE_SCN_CNT_CODE | ZERO_CC_IMAGE_SCN_MEM_EXECUTE | ZERO_CC_IMAGE_SCN_MEM_READ;

    /* 2. .rdata */
    memcpy(sec[1].name, ".rdata\0\0", 8);
    sec[1].virtual_size = total_rdata_size > 0 ? total_rdata_size : 1;
    sec[1].virtual_address = rdata_rva;
    sec[1].size_of_raw_data = rdata_raw_size;
    sec[1].pointer_to_raw_data = rdata_raw_size > 0 ? rdata_raw_off : 0;
    sec[1].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA | ZERO_CC_IMAGE_SCN_MEM_READ;

    /* 3. .data */
    memcpy(sec[2].name, ".data\0\0\0", 8);
    sec[2].virtual_size = total_data_virt > 0 ? total_data_virt : 1;
    sec[2].virtual_address = data_rva;
    sec[2].size_of_raw_data = data_raw_size;
    sec[2].pointer_to_raw_data = data_raw_size > 0 ? data_raw_off : 0;
    sec[2].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA | ZERO_CC_IMAGE_SCN_MEM_READ | ZERO_CC_IMAGE_SCN_MEM_WRITE;

    if (has_unwind) {
        /* 4. .pdata */
        memcpy(sec[sec_idx].name, ".pdata\0\0", 8);
        sec[sec_idx].virtual_size = total_pdata_size;
        sec[sec_idx].virtual_address = pdata_rva;
        sec[sec_idx].size_of_raw_data = pdata_raw_size;
        sec[sec_idx].pointer_to_raw_data = pdata_raw_off;
        sec[sec_idx].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA | ZERO_CC_IMAGE_SCN_MEM_READ;
        sec_idx++;

        /* 5. .xdata */
        memcpy(sec[sec_idx].name, ".xdata\0\0", 8);
        sec[sec_idx].virtual_size = total_xdata_size;
        sec[sec_idx].virtual_address = xdata_rva;
        sec[sec_idx].size_of_raw_data = xdata_raw_size;
        sec[sec_idx].pointer_to_raw_data = xdata_raw_off;
        sec[sec_idx].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA | ZERO_CC_IMAGE_SCN_MEM_READ;
        sec_idx++;
    }

    /* .idata */
    memcpy(sec[sec_idx].name, ".idata\0\0", 8);
    sec[sec_idx].virtual_size = idata_raw_size;
    sec[sec_idx].virtual_address = idata_rva;
    sec[sec_idx].size_of_raw_data = idata_raw_size;
    sec[sec_idx].pointer_to_raw_data = idata_raw_off;
    sec[sec_idx].characteristics = ZERO_CC_IMAGE_SCN_CNT_INITIALIZED_DATA | ZERO_CC_IMAGE_SCN_MEM_READ | ZERO_CC_IMAGE_SCN_MEM_WRITE;

    fwrite(&dos, 1, sizeof(dos), f);
    fwrite(dos_stub, 1, sizeof(dos_stub), f);
    fwrite(&pe_sig, 1, sizeof(pe_sig), f);
    fwrite(&coff, 1, sizeof(coff), f);
    fwrite(&opt, 1, sizeof(opt), f);
    fwrite(sec, 1, num_sections * sizeof(ZeroCCSectionHeader), f);

    size_t written_hdr = sizeof(dos) + sizeof(dos_stub) + sizeof(pe_sig) +
                         sizeof(coff) + sizeof(opt) + num_sections * sizeof(ZeroCCSectionHeader);
    while (written_hdr < headers_size_aligned) {
        fputc(0, f);
        written_hdr++;
    }

    fwrite(merged_text, 1, total_text_size, f);
    for (size_t i = total_text_size; i < text_raw_size; i++) fputc(0x90, f);

    if (merged_rdata && total_rdata_size > 0) {
        fwrite(merged_rdata, 1, total_rdata_size, f);
    }
    for (size_t i = total_rdata_size; i < rdata_raw_size; i++) fputc(0, f);

    if (merged_data && total_data_size > 0) {
        fwrite(merged_data, 1, total_data_size, f);
    }
    for (size_t i = total_data_size; i < data_raw_size; i++) fputc(0, f);

    if (has_unwind) {
        fwrite(merged_pdata, 1, pdata_raw_size, f);
        fwrite(merged_xdata, 1, xdata_raw_size, f);
    }

    fwrite(idata_buf, 1, idata_raw_size, f);
    fclose(f);

    /* Free all resources */
    free(merged_text);
    free(merged_rdata);
    free(merged_data);
    free(merged_pdata);
    free(merged_xdata);
    free(idata_buf);
    free(syms);
    free(imports);
    free(text_offs);
    free(rdata_offs);
    free(data_offs);
    free(bss_offs);
    free(pdata_offs);
    free(xdata_offs);
    for (size_t k = 0; k < obj_count; k++) {
        zero_cc_coff_parsed_object_free(&objs[k]);
        free(sec_live[k]);
    }
    free(sec_live);
    free(objs);

    return true;
}
