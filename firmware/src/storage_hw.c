/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* The firmware side of storage.c (FELUCCA_FLASH): flash reads in short IRQ-off windows so the
 * audio keeps up, erases and writes only inside the storage areas, the audio buffer silenced
 * first. The host tests (storage_test.c) provide their own st_* on a simulated NOR. */
static uint8_t flash_ok;                 /* JEDEC id matched at boot (persist_boot) */
#if FELUCCA_CLEAN_INSTALL_LAYOUT || FELUCCA_INITIALIZED_UPDATE
/* The first boot of a clean-install image can still see OLD FUN/USER sectors.
 * NO ordinary persistent save may write until a committed MPS1 marker is
 * checked at boot. Only the synchronous confirmed FORMAT command temporarily
 * enables writes. LIB96 also performs the same guarded transaction on boot
 * before any old state is loaded, unlocking normal writes only after verify. */
static uint8_t clean_layout_normal_writes;
#endif
/* Watchdog breadcrumbs for synchronous storage I/O. The WDT remains armed:
 * a genuinely stuck LCD/SPI/core park still resets. Feed only at operation
 * boundaries, never in the wait loop while XIP is unavailable. */
enum { DBG_FLASH_READ=0x21, DBG_FLASH_ERASE=0x22, DBG_FLASH_PROG=0x23,
       DBG_MPR_ERASE=0x24, DBG_MPR_PROG=0x25, DBG_LIB_ERASE=0x26, DBG_LIB_PROG=0x27,
       DBG_READ_PARK=0x28, DBG_READ_SPI=0x29, DBG_READ_RESTORE=0x2A };
static uint32_t flash_checkpoint_begin(uint32_t stage)
{
    uint32_t old=felucca_dbg.stage;
    felucca_dbg.stage=stage;
    fm1_wdt_feed();
    return old;
}
static void flash_checkpoint_end(uint32_t old)
{
    fm1_wdt_feed();
    felucca_dbg.stage=old;
}
static int st_read(uint32_t off, void *dst, uint32_t n)   /* 256-byte IRQ-off windows: audio keeps up */
{
    uint8_t *d = dst;
    uint32_t stage=flash_checkpoint_begin(DBG_FLASH_READ);
    lcd_sync(); /* Finish any outstanding display DMA before flash access. */
    while (n) {
        uint32_t k = n > 256u ? 256u : n;
        felucca_dbg.stage=DBG_READ_PARK;
        uint32_t f=irq_save();
        felucca_dbg.stage=DBG_READ_SPI;
        FL_LED_QUIET();
        int rc = FL_FAR(fl_read_ram)(off, d, k);
        felucca_dbg.stage=DBG_READ_RESTORE;
        irq_restore(f);
        if (rc) {
            flash_checkpoint_end(stage);
            return rc;
        }
        fm1_wdt_feed();
        off += k;
        d += k;
        n -= k;
    }
    flash_checkpoint_end(stage);
    return 0;
}
static void audio_silence(void)                 /* IRQs off: the DMA would loop stale audio (buzz) */
{
    uint32_t i;
    for (i = 0; i < sizeof abuf / sizeof abuf[0]; i++)
        abuf[i] = 0;
}
static int st_erase(uint32_t off)
{
#if FELUCCA_FLASH_DIAG
    (void)off;
    return -9; /* diagnostic image never changes ordinary project/USER/settings sectors */
#else
    uint32_t took, f;
    int rc;
#if FELUCCA_CLEAN_INSTALL_LAYOUT || FELUCCA_INITIALIZED_UPDATE
    if (!clean_layout_normal_writes) return -10; /* pre-format cold boot lock */
#endif
    if (!FL_STORE_OK(off, 0x1000u))
        return -8;
    uint32_t stage=flash_checkpoint_begin(DBG_FLASH_ERASE);
    lcd_sync();
    f = irq_save();
    FL_LED_QUIET();
    audio_silence();
    rc = FL_FAR(fl_erase4k_ram)(off, &took);
    irq_restore(f);
    flash_checkpoint_end(stage);
    return rc;
#endif
}
static int st_prog(uint32_t off, const void *src, uint32_t n)
{
#if FELUCCA_FLASH_DIAG
    (void)off; (void)src; (void)n;
    return -9; /* writes blocked even if a normal UI SAVE path is invoked */
#else
#if FELUCCA_CLEAN_INSTALL_LAYOUT || FELUCCA_INITIALIZED_UPDATE
    if (!clean_layout_normal_writes) return -10; /* no pre-format USER/settings writes */
#endif
    if (!FL_STORE_OK(off, n))                   /* only inside the storage areas */
        return -8;
    uint32_t stage=flash_checkpoint_begin(DBG_FLASH_PROG);
    lcd_sync();
    int rc=fl_write(off,src,n);
    flash_checkpoint_end(stage);
    return rc;
#endif
}
