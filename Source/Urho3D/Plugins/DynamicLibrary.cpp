// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#include "Urho3D/Precompiled.h"

#include "Urho3D/Plugins/DynamicLibrary.h"

#include "Urho3D/IO/File.h"
#include "Urho3D/IO/Log.h"
#if URHO3D_SCRIPT_RUNTIME
#   include "Urho3D/Script/Script.h"
#endif

#if _WIN32
#   include <windows.h>
#else
#   include "Urho3D/Core/PE.h"
#   include <dlfcn.h>
#endif
#if __linux__
#   include <elf.h>
#   if URHO3D_64BIT
using Elf_Ehdr = Elf64_Ehdr;
using Elf_Phdr = Elf64_Phdr;
using Elf_Shdr = Elf64_Shdr;
using Elf_Sym = Elf64_Sym;
#   else
using Elf_Ehdr = Elf32_Ehdr;
using Elf_Phdr = Elf32_Phdr;
using Elf_Shdr = Elf32_Shdr;
using Elf_Sym = Elf32_Sym;
#   endif
#endif
#if __APPLE__
struct mach_header
{
    uint32_t magic;
    uint32_t cputype;
    uint32_t cpusubtype;
    uint32_t filetype;
    uint32_t ncmds;
    uint32_t sizeofcmds;
    uint32_t flags;
#if URHO3D_64BIT
    uint32_t reserved;
#endif
};


#if URHO3D_64BIT
const unsigned MACHO_MAGIC = 0xFEEDFACF;
#else
const unsigned MACHO_MAGIC = 0xFEEDFACE;
#endif

struct nlist
{
    int32_t n_strx;
    uint8_t n_type;
    uint8_t n_sect;
    int16_t n_desc;
#if URHO3D_64BIT
    uint64_t n_value;
#else
    uint32_t n_value;
#endif
};

struct load_command
{
    uint32_t cmd;
    uint32_t cmdsize;
};
struct symtab_command : load_command
{
    uint32_t symoff;
    uint32_t nsyms;
    uint32_t stroff;
    uint32_t strsize;
};

struct dysymtab_command : load_command
{
    uint32_t ilocalsym;
    uint32_t nlocalsym;
    uint32_t iextdefsym;
    uint32_t nextdefsym;
    uint32_t iundefsym;
    uint32_t nundefsym;
    uint32_t tocoff;
    uint32_t ntoc;
    uint32_t modtaboff;
    uint32_t nmodtab;
    uint32_t extrefsymoff;
    uint32_t nextrefsyms;
    uint32_t indirectsymoff;
    uint32_t nindirectsyms;
    uint32_t extreloff;
    uint32_t nextrel;
    uint32_t locreloff;
    uint32_t nlocrel;
};
#endif

namespace Urho3D
{

template<typename T>
static bool IsValidPtr(const ea::vector<unsigned char>& data, const T* p)
{
    return reinterpret_cast<std::uintptr_t>(p) >= reinterpret_cast<std::uintptr_t>(data.data()) &&
           reinterpret_cast<std::uintptr_t>(p) + sizeof(T) <= reinterpret_cast<std::uintptr_t>(data.data() + data.size());
}

template<typename T>
static bool IsValidPtr(const ea::vector<unsigned char>& data, const T* p, unsigned len)
{
    return reinterpret_cast<std::uintptr_t>(p) >= reinterpret_cast<std::uintptr_t>(data.data()) &&
           reinterpret_cast<std::uintptr_t>(p) + len <= reinterpret_cast<std::uintptr_t>(data.data() + data.size());
}

DynamicLibrary::DynamicLibrary(Context* context)
    : Object(context)
{
}

DynamicLibrary::~DynamicLibrary()
{
    if (handle_ != 0)
        Unload();
}

bool DynamicLibrary::Load(const ea::string& path)
{
#if URHO3D_PLUGINS
    if (handle_ != 0)
    {
        URHO3D_LOGERROR("Plugin {} is already loaded.", path_);
        return false;
    }

    moduleType_ = ReadModuleInformation(context_, path);
    if (moduleType_ == MODULE_INVALID)
        return false;

#if URHO3D_SCRIPT_RUNTIME
    if (moduleType_ == MODULE_MANAGED)
        handle_ = (uintptr_t)Script::GetRuntimeApi()->LoadAssembly(path.data());
    else
#endif  // URHO3D_SCRIPT_RUNTIME
    {
#if _WIN32
        handle_ = (uintptr_t)LoadLibrary(path.data());
#elif __linux__ || __APPLE__ || __EMSCRIPTEN__
        handle_ = (uintptr_t)dlopen(path.c_str(), RTLD_NOW);
#else
        URHO3D_LOGERROR("Plugin loading is not supported on this platform.");
#endif
    }
    if (handle_ != 0)
    {
        path_ = path;
        return true;
    }
    else
    {
        path_.clear();
        moduleType_ = MODULE_INVALID;
#if __linux__ || __APPLE__ || __EMSCRIPTEN__
        URHO3D_LOGERROR("dlerror: {}", dlerror());
#endif
    }
#endif  // URHO3D_PLUGINS
    return false;
}

bool DynamicLibrary::Unload()
{
#if URHO3D_PLUGINS
    if (handle_ == 0)
        return false;

#if URHO3D_SCRIPT_RUNTIME
    if (moduleType_ == MODULE_MANAGED)
    {
        Script::GetRuntimeApi()->FreeGCHandle((void*)handle_);
    }
    else
#endif  // URHO3D_SCRIPT_RUNTIME
    {
#if _WIN32
        FreeLibrary((HMODULE)handle_);
#elif __linux__ || __APPLE__ || __EMSCRIPTEN__
        dlclose((void*)handle_);
#else
        URHO3D_LOGERROR("Plugin loading is not supported on this platform.");
        return false;
#endif  // __linux__ || __APPLE__ || __EMSCRIPTEN__
    }

    handle_ = 0;
    path_.clear();
    moduleType_ = MODULE_INVALID;
    return true;
#else
    return false;
#endif  // URHO3D_PLUGINS
}

void* DynamicLibrary::GetSymbol(const ea::string& symbol)
{
#if URHO3D_PLUGINS
#if URHO3D_SCRIPT_RUNTIME
    if (moduleType_ != MODULE_NATIVE)
    {
        URHO3D_LOGERROR("Symbol retrieval is not supported for this type of module.");
        return nullptr;
    }
#endif  // URHO3D_SCRIPT_RUNTIME

#if _WIN32
    return (void*)GetProcAddress((HMODULE)handle_, symbol.c_str());
#elif __linux__ || __APPLE__ || __EMSCRIPTEN__
    return dlsym((void*)handle_, symbol.c_str());
#else
    URHO3D_LOGERROR("Plugin symbol retrieval is not supported on this platform.");
    return nullptr;
#endif  // __linux__ || __APPLE__
#else
    return nullptr;
#endif  // URHO3D_PLUGINS
}

ModuleType DynamicLibrary::ReadModuleInformation(Context* context, const ea::string& path, unsigned* pdbPathOffset, unsigned* pdbPathLength)
{
#if URHO3D_PLUGINS
    // This function implements a naive check for plugin validity. Proper check would parse executable headers and look
    // for relevant exported function names.
    ea::vector<unsigned char> data;
    const char pluginEntryPoint[] = "PluginDynamicLibraryMain";

#if __linux__
    // ELF magic
    if (path.ends_with(".so"))
    {
        File file(context);
        if (!file.Open(path, FILE_READ))
            return MODULE_INVALID;

        data.resize(file.GetSize());
        if (file.Read(data.data(), data.size()) != data.size())
            return MODULE_INVALID;

        // Elf header parsing code based on elfdump by Owen Klan.
        auto* hdr = reinterpret_cast<Elf_Ehdr*>(data.data());
        if (!IsValidPtr(data, hdr) || strncmp(reinterpret_cast<const char*>(hdr->e_ident), ELFMAG, SELFMAG) != 0)
            // Not elf.
            return MODULE_INVALID;

        if (hdr->e_type != ET_DYN)
            return MODULE_INVALID;

        // Find symbol name table
        unsigned symNameTableOffset = 0;
        {
            auto* shdr = reinterpret_cast<Elf_Shdr*>(data.data() + hdr->e_shoff + sizeof(Elf_Shdr) * hdr->e_shstrndx);
            if (!IsValidPtr(data, shdr))
                return MODULE_INVALID;

            auto nameTableOffset = shdr->sh_offset;
            shdr = reinterpret_cast<Elf_Shdr*>(data.data() + hdr->e_shoff);

            for (auto i = 0; i < hdr->e_shnum; i++)
            {
                if (!IsValidPtr(data, shdr))
                    return MODULE_INVALID;

                const char* tabNamePtr = reinterpret_cast<const char*>(data.data() + nameTableOffset + shdr->sh_name);
                const char strTabName[] = ".strtab";

                if (!IsValidPtr(data, tabNamePtr, sizeof(strTabName)))
                    return MODULE_INVALID;

                if (strncmp(tabNamePtr, strTabName, sizeof(strTabName)) == 0)
                {
                    symNameTableOffset = shdr->sh_offset;
                    break;
                }
                else
                    ++shdr;
            }
        }

        if (symNameTableOffset == 0)
            return MODULE_INVALID;

        // Find PluginDynamicLibraryMain symbol
        {
            auto shoff = hdr->e_shoff;
            Elf_Shdr* sectab = nullptr;
            do
            {
                sectab = reinterpret_cast<Elf_Shdr*>(data.data() + shoff);
                if (!IsValidPtr(data, sectab))
                    return MODULE_INVALID;
                shoff += sizeof(Elf_Shdr);
            } while (sectab->sh_type != SHT_SYMTAB);

            shoff = sectab->sh_offset;
            auto num = sectab->sh_size / sectab->sh_entsize;
            ea::string funcName;
            for (auto i = 0; i < num; i++)
            {
                auto* symbol = reinterpret_cast<Elf_Sym*>(data.data() + shoff);
                if (!IsValidPtr(data, symbol))
                    return MODULE_INVALID;
                shoff += sizeof(Elf_Sym);

                const char* funcNamePtr = reinterpret_cast<const char*>(data.data() + symNameTableOffset + symbol->st_name);
                if (!IsValidPtr(data, funcNamePtr, sizeof(pluginEntryPoint)))
                    return MODULE_INVALID;

                if (strncmp(funcNamePtr, pluginEntryPoint, sizeof(pluginEntryPoint)) == 0)
                    return MODULE_NATIVE;
            }
        }
    }
#endif  // __linux__

#if __EMSCRIPTEN__

    if (!path.ends_with(".so"))
        return MODULE_INVALID;

    File file(context);
    if (!file.Open(path, FILE_READ) || file.GetSize() < 4)
        return MODULE_INVALID;

    unsigned char magic[4]{};
    if (file.Read(magic, 4) != 4)
        return MODULE_INVALID;

    // WebAssembly binary magic: \0asm
    if (magic[0] != 0x00 || magic[1] != 'a' || magic[2] != 's' || magic[3] != 'm')
        return MODULE_INVALID;

    return MODULE_NATIVE;

#endif // __EMSCRIPTEN__

#if _WIN32 || URHO3D_SCRIPT_RUNTIME
    if (path.ends_with(".dll"))
    {
        File file(context);
        if (!file.Open(path.data(), FILE_READ))
            return MODULE_INVALID;

        data.resize(file.GetSize());
        if (file.Read(data.data(), data.size()) != data.size())
            return MODULE_INVALID;

        auto* dos = reinterpret_cast<PIMAGE_DOS_HEADER>(data.data());

        if (!IsValidPtr(data, dos) || dos->e_magic != IMAGE_DOS_SIGNATURE)
            return MODULE_INVALID;

        auto* nt = reinterpret_cast<PIMAGE_NT_HEADERS>(data.data() + dos->e_lfanew);
        if (!IsValidPtr(data, dos) || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR_MAGIC)
            return MODULE_INVALID;

        const auto& eatDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
        const auto& netDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR];
        const auto& dbgDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];

        // Find pdb
        if (pdbPathOffset != nullptr)
        {
            *pdbPathOffset = 0;
            if (dbgDir.VirtualAddress && dbgDir.Size)
            {
                uint32_t offset = 0;
                // Convert dbgDir.VirtualAddress virtual address to offset in physical file.
                for (auto *sect = IMAGE_FIRST_SECTION(nt), *end = sect + nt->FileHeader.NumberOfSections; sect < end && offset == 0; sect++)
                {
                    if (dbgDir.VirtualAddress >= sect->VirtualAddress && dbgDir.VirtualAddress < sect->VirtualAddress + sect->Misc.VirtualSize)
                        offset = dbgDir.VirtualAddress - (sect->VirtualAddress - sect->PointerToRawData);
                }

                if (offset != 0)
                {
                    auto* debugEntries = reinterpret_cast<PIMAGE_DEBUG_DIRECTORY>(data.data() + offset);
                    if (IsValidPtr(data, debugEntries, dbgDir.Size))
                    {
                        for (unsigned i = 0, numEntries = dbgDir.Size / sizeof(IMAGE_DEBUG_DIRECTORY); i < numEntries; i++)
                        {
                            if (debugEntries[i].Type == IMAGE_DEBUG_TYPE_CODEVIEW)
                            {
                                struct CodeViewData
                                {
                                    /* 000 */ uint32_t magic;
                                    /* 004 */ uint8_t guid[16];
                                    /* 014 */ uint32_t age;
                                    /* 018 */ char pdbPath[];
                                };

                                auto* codeViewData = reinterpret_cast<CodeViewData*>(data.data() + debugEntries[i].PointerToRawData);
                                if (IsValidPtr(data, codeViewData, debugEntries[i].SizeOfData))
                                {
                                    if (codeViewData->magic == 0x53445352)
                                    {
                                        *pdbPathOffset = (uintptr_t)&codeViewData->pdbPath - (uintptr_t)data.data();
                                        if (pdbPathLength != nullptr)
                                            *pdbPathLength = strnlen(codeViewData->pdbPath, debugEntries[i].PointerToRawData - offsetof(CodeViewData, pdbPath));
                                    }
                                    else
                                    {
                                        URHO3D_LOGERROR("Unsupported CodeView version.");
                                        return MODULE_INVALID;
                                    }
                                }
                                else
                                    return MODULE_INVALID;
                                break;
                            }
                        }
                    }
                }
            }
        }

        // Detect if dll is native or managed
        if (netDir.VirtualAddress != 0)
        {
#if URHO3D_SCRIPT_RUNTIME
            // Verify that plugin has a class that inherits from Plugin.
            if (auto* scriptApi = Script::GetRuntimeApi())
            {
                if (scriptApi->VerifyAssembly(path.data()))
                    return MODULE_MANAGED;
            }
#endif
        }
#if _WIN32
        else if (eatDir.VirtualAddress > 0)
        {
            // Verify that plugin has exported function named PluginDynamicLibraryMain.
            // Find section that contains EAT.

            unsigned firstSectionOffset = dos->e_lfanew + FIELD_OFFSET(IMAGE_NT_HEADERS, OptionalHeader) + nt->FileHeader.SizeOfOptionalHeader;
            uint32_t eatModifier = 0;
            for (auto i = 0; i < nt->FileHeader.NumberOfSections; i++)
            {
                auto* section = reinterpret_cast<PIMAGE_SECTION_HEADER>(data.data() + firstSectionOffset + i * sizeof(IMAGE_SECTION_HEADER));
                if (!IsValidPtr(data, section))
                    return MODULE_INVALID;

                if (eatDir.VirtualAddress >= section->VirtualAddress && eatDir.VirtualAddress < (section->VirtualAddress + section->SizeOfRawData))
                {
                    eatModifier = section->VirtualAddress - section->PointerToRawData;
                    break;
                }
            }

            auto* eat = reinterpret_cast<PIMAGE_EXPORT_DIRECTORY>(data.data() + eatDir.VirtualAddress - eatModifier);
            if (!IsValidPtr(data, eat))
                return MODULE_INVALID;

            unsigned namesOffset = eat->AddressOfNames - eatModifier;
            for (auto i = 0; i < eat->NumberOfFunctions; i++)
            {
                uint32_t* nameOffset = reinterpret_cast<unsigned*>(data.data() + namesOffset + i * sizeof(uint32_t));
                if (!IsValidPtr(data, nameOffset))
                    return MODULE_INVALID;

                const char* funcNamePtr = reinterpret_cast<const char*>(data.data() + *nameOffset - eatModifier);
                if (!IsValidPtr(data, funcNamePtr, sizeof(pluginEntryPoint)))
                    return MODULE_INVALID;

                if (strncmp(funcNamePtr, pluginEntryPoint, sizeof(pluginEntryPoint)) == 0)
                    return MODULE_NATIVE;
            }
        }
#endif  // _WIN32
    }
#endif  // _WIN32 || URHO3D_SCRIPT_RUNTIME
#if __APPLE__
    if (path.ends_with(".dylib"))
    {
        File file(context);
        if (!file.Open(path.data(), FILE_READ))
            return MODULE_INVALID;

        data.resize(file.GetSize());
        if (file.Read(data.data(), data.size()) != data.size())
            return MODULE_INVALID;

        auto* hdr = reinterpret_cast<mach_header*>(data.data());

        if (!IsValidPtr(data, hdr) || hdr->magic != MACHO_MAGIC || hdr->filetype != 6 /*dylib*/)
            return MODULE_INVALID;

        symtab_command* symtab = nullptr;
        dysymtab_command* dysymtab = nullptr;
        unsigned offset = sizeof(mach_header);
        for (unsigned i = 0; i < hdr->ncmds; i++)
        {
            auto* cmd = reinterpret_cast<load_command*>(data.data() + offset);
            if (!IsValidPtr(data, cmd))
                return MODULE_INVALID;

            if (cmd->cmd == 0x2)            // SYMTAB
            {
                symtab = reinterpret_cast<symtab_command*>(cmd);
                if (!IsValidPtr(data, symtab))
                    return MODULE_INVALID;
            }
            else if (cmd->cmd == 0xB)   // DYSYMTAB
            {
                dysymtab = reinterpret_cast<dysymtab_command*>(cmd);
                if (!IsValidPtr(data, dysymtab))
                    return MODULE_INVALID;
            }

            if (symtab && dysymtab)
                break;

            offset += cmd->cmdsize;
        }

        if (!symtab || !dysymtab)
            return MODULE_INVALID;

        const char* strtab = reinterpret_cast<const char*>(data.data() + symtab->stroff);
        const nlist* lists = reinterpret_cast<nlist*>(data.data() + symtab->symoff);

        if (!IsValidPtr(data, lists, sizeof(nlist) * symtab->nsyms))
            return MODULE_INVALID;

        if (!IsValidPtr(data, strtab, symtab->strsize))
            return MODULE_INVALID;

        for (unsigned i = dysymtab->ilocalsym; i < dysymtab->ilocalsym + dysymtab->nlocalsym; i++)
        {
            const char* name = strtab + lists[i].n_strx;
            if (strncmp(name, pluginEntryPoint, sizeof(pluginEntryPoint)) == 0)
                return MODULE_NATIVE;
        }
    }
#endif  // __APPLE__
#endif  // URHO3D_PLUGINS
    return MODULE_INVALID;
}

Plugin* DynamicLibrary::InstantiatePlugin()
{
    if (moduleType_ == MODULE_NATIVE)
    {
        if (void* main = GetSymbol("PluginDynamicLibraryMain"))
            return reinterpret_cast<Plugin*(*)(Context*)>(main)(context_);
    }
#if URHO3D_SCRIPT_RUNTIME
    else if (moduleType_ == MODULE_MANAGED)
        return Script::GetRuntimeApi()->CreatePlugin((void*)handle_);
#endif
    return nullptr;
}

}
