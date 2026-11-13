/* Same C031C6 memory map. Tasks have their own separately accounted stacks.
 * MSP covers startup and exceptions, with its high-water measured in each run. */
BT_MSP_SIZE = 0x600;
INCLUDE STM32C031C6Tx_FLASH.ld
