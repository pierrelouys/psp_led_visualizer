/*
 * sceled_import.S - import stub for sceLedSetMode (sceLed_driver, led.prx).
 * NID 0xEA24BE03 as listed in psplibdoc; MSSTOR.PRX and WLAN.PRX import the same one.
 * The PSPSDK has no stub for this library.
 */
	.set noreorder

#include "pspimport.s"

	IMPORT_START	"sceLed_driver",0x00090000
	IMPORT_FUNC	"sceLed_driver",0xEA24BE03,sceLedSetMode
