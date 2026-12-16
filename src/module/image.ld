/* made by tools/mkapi.py from modules.def: do not edit: the whole app slot: core, system, modules (map.h). The rest of the slot stays 0xFF. */
SECTIONS {
  .core 0x01E00100 : { *core*.bin(.data) }
  .system 0x01E06000 : { *system*.bin(.data) }
  .m_weather 0x01E39000 : { *mod/weather.bin(.data) }
  .m_heard 0x01E39800 : { *mod/heard.bin(.data) }
  .m_sysinfo 0x01E3F000 : { *mod/sysinfo.bin(.data) }
  .m_launch 0x01E3F800 : { *mod/launch.bin(.data) }
  .m_taskman 0x01E46000 : { *mod/taskman.bin(.data) }
  .m_emerg 0x01E47000 : { *mod/emerg.bin(.data) }
  .m_help 0x01E49000 : { *mod/help.bin(.data) }
  .m_pager 0x01E4B000 : { *mod/pager.bin(.data) }
  .m_radioapp 0x01E4D000 : { *mod/radioapp.bin(.data) }
  .m_fmradio 0x01E50000 : { *mod/fmradio.bin(.data) }
  ASSERT(SIZEOF(.core) <= 0x5F00, "the core is too big")
  ASSERT(SIZEOF(.system) <= 0x33000, "the system is too big: leave something out (features.mk)")
}
