#pragma once
namespace c1living {
inline bool FeeLayout(Id base,std::uint32_t image) noexcept {
    if (!MatchesBuild(base,image)) return false;
    __try {
        if (std::memcmp(reinterpret_cast<const void*>(base+0x71A169),"\xf3\x0f\x11\x43\x20\x48\x03\xca\x89\x73\x4c\xe8\x57\xe0\xfd\xff",16)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0x71ACBD),"\xf3\x0f\x11\x41\x20\xb0\x01\xeb\x02\x32\xc0\x48\x83\xc4\x28\xc3",16)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0x71A61F),"\x48\x8b\x4f\x08\x48\x81\xc1\x48\x01\x00\x00\xe8\x51\x07\x00\x00",16)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0x71A0A8),"\xe8\x1f\x00\x00\x00",5)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0x3EBA53),"\xe8\x1c\xe6\x32\x00",5)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0x71AB89),"\xe8\xf2\x00\x00\x00",5)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0x1CBA03C),"\xe8\x3f\x0c\xa6\xfe",5)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0x1CBA0FC),"\xe8\x7f\x0b\xa6\xfe",5)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0xB0A216),"\xe8\x0d\xfe\x1a\x01",5)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0x931397),"\xe8\x8c\x8c\x38\x01",5)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0x9313C9),"\xe8\x1a\x8d\x38\x01",5)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0xB0A20C),"\xe8\xaf\xfe\x1a\x01",5)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0xB0A673),"\xe8\x10\xff\xc0\xff",5)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0x3EBA6D),"\xe8\xba\xeb\x71\x00",5)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0x1CBA0D4),"\xe9\xa7\x0b\xa6\xfe",5)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0x71A594),"\x48\x81\xec\xc0\x00\x00\x00",7)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0xB0A644),"\x48\x81\xec\x90\x00\x00\x00",7)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0x3DC410),"\xe8\x93\x15\x00\x00",5)) return false;
        if (std::memcmp(reinterpret_cast<const void*>(base+0x3DD9B8),"\x48\x8d\xac\x24\xe0\xc4\xff\xff\xb8\x20\x3c\x00\x00\xe8\x76\x1d\x86\x00\x48\x2b\xe0",21)) return false;
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
} // namespace c1living
