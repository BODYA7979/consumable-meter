/* Linker script to configure memory regions. */
/* S140 v7.x layout: application starts at 0x27000 (vs 0x26000 for S140 v6). */
/* Used by boards/supermini_nrf52840_v7.json for SuperMini boards that ship   */
/* the UF2 bootloader carrying SoftDevice S140 7.3.0. The BSP only provides    */
/* nrf52840_s140_v6.ld, so this v7 variant lives in the repo root (the linker  */
/* resolves the basename via the current working directory). RAM origin stays  */
/* 0x20006000 — the Adafruit core uses a fixed app RAM base for both SD vers.   */

SEARCH_DIR(.)
GROUP(-lgcc -lc -lnosys)

MEMORY
{
  FLASH (rx)     : ORIGIN = 0x27000, LENGTH = 0xED000 - 0x27000

  /* SRAM required by Softdevice depend on
   * - Attribute Table Size (Number of Services and Characteristics)
   * - Vendor UUID count
   * - Max ATT MTU
   * - Concurrent connection peripheral + central + secure links
   * - Event Len, HVN queue, Write CMD queue
   */ 
  RAM (rwx) :  ORIGIN = 0x20006000, LENGTH = 0x20040000 - 0x20006000
}

SECTIONS
{
  . = ALIGN(4);
  .svc_data :
  {
    PROVIDE(__start_svc_data = .);
    KEEP(*(.svc_data))
    PROVIDE(__stop_svc_data = .);
  } > RAM
  
  .fs_data :
  {
    PROVIDE(__start_fs_data = .);
    KEEP(*(.fs_data))
    PROVIDE(__stop_fs_data = .);
  } > RAM
} INSERT AFTER .data;

INCLUDE "nrf52_common.ld"
