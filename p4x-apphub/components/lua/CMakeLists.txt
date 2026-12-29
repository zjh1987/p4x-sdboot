# Lua 5.4.7 (MIT) vendored as an ESP-IDF component.
# The standalone interpreter (lua.c), test driver (ltests.c) and single-file
# amalgamation (onelua.c) are not compiled; the firmware embeds the VM.
set(LUA_CORE_SRCS
    "lua-5.4.7/lapi.c"
    "lua-5.4.7/lauxlib.c"
    "lua-5.4.7/lbaselib.c"
    "lua-5.4.7/lcode.c"
    "lua-5.4.7/lcorolib.c"
    "lua-5.4.7/lctype.c"
    "lua-5.4.7/ldblib.c"
    "lua-5.4.7/ldebug.c"
    "lua-5.4.7/ldo.c"
    "lua-5.4.7/ldump.c"
    "lua-5.4.7/lfunc.c"
    "lua-5.4.7/lgc.c"
    "lua-5.4.7/llex.c"
    "lua-5.4.7/lmathlib.c"
    "lua-5.4.7/lmem.c"
    "lua-5.4.7/lobject.c"
    "lua-5.4.7/lopcodes.c"
    "lua-5.4.7/lparser.c"
    "lua-5.4.7/lstate.c"
    "lua-5.4.7/lstring.c"
    "lua-5.4.7/lstrlib.c"
    "lua-5.4.7/ltable.c"
    "lua-5.4.7/ltablib.c"
    "lua-5.4.7/ltm.c"
    "lua-5.4.7/lundump.c"
    "lua-5.4.7/lutf8lib.c"
    "lua-5.4.7/lvm.c"
    "lua-5.4.7/lzio.c"
)

idf_component_register(
    SRCS ${LUA_CORE_SRCS}
    INCLUDE_DIRS "lua-5.4.7"
    REQUIRES freertos
)

# Lua's sources are warning-clean C99; silence the few -Wsign-compare and
# unused-parameter notes that show up on RISC-V GCC.
target_compile_options(${COMPONENT_LIB} PRIVATE
    -Wno-sign-compare
    -Wno-unused-parameter
    -Wno-unused-function
    -Wno-clobbered
    -Wno-array-bounds
)
