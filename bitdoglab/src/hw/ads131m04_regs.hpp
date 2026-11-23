#pragma once
/* Comandos e registradores do ADS131M04 (SBAS890D). Palavras de 24 bits com
 * os 16 bits uteis alinhados a esquerda. Mesmo mapa ja conferido no firmware
 * do XIAO (enderecos de CFG/THRSHLD/CHn_CFG corrigidos la). */
#include <cstdint>

#define ADS_FRAME_WORDS 6  /* resposta/status + 4 canais + CRC */
#define ADS_FRAME_BYTES 18 /* 6 palavras x 3 bytes (WLENGTH = 24 bits) */

#define ADS_CMD_NULL 0x0000
#define ADS_CMD_RESET 0x0011
#define ADS_CMD_STANDBY 0x0022
#define ADS_CMD_WAKEUP 0x0033
#define ADS_CMD_LOCK 0x0555
#define ADS_CMD_UNLOCK 0x0655
#define ADS_CMD_RREG(a, n) ((uint16_t)(0xA000 | (((a) & 0x3F) << 7) | (((n) - 1) & 0x7F)))
#define ADS_CMD_WREG(a, n) ((uint16_t)(0x6000 | (((a) & 0x3F) << 7) | (((n) - 1) & 0x7F)))
#define ADS_ACK_WREG(a, n) ((uint16_t)(0x4000 | (((a) & 0x3F) << 7) | (((n) - 1) & 0x7F)))
#define ADS_RESP_RESET 0xFF24 /* resposta ao RESET no quadro seguinte (ADS131M04) */

#define ADS_REG_ID 0x00
#define ADS_REG_STATUS 0x01
#define ADS_REG_MODE 0x02
#define ADS_REG_CLOCK 0x03
#define ADS_REG_GAIN 0x04
/* 0x05 RESERVED */
#define ADS_REG_CFG 0x06
#define ADS_REG_THRSHLD_MSB 0x07
#define ADS_REG_THRSHLD_LSB 0x08
#define ADS_REG_CH_CFG(n) (0x09 + 5 * (n)) /* CH0=0x09 CH1=0x0E CH2=0x13 CH3=0x18 */

/* MODE (0x02) */
#define ADS_MODE_RESET_FLAG (1u << 10)
#define ADS_MODE_DRDY_FMT (1u << 0) /* 1 = DRDY em pulso */

/* CLOCK (0x03): CHx_EN[11:8] | OSR[4:2] | PWR[1:0] */
#define ADS_CLOCK_OSR_SHIFT 2
#define ADS_CLOCK_OSR_MASK (0x7u << ADS_CLOCK_OSR_SHIFT)
#define ADS_CLOCK_PWR_MASK 0x3u
#define ADS_CLOCK_CHEN_SHIFT 8
#define ADS_CLOCK_CHEN_MASK (0xFu << ADS_CLOCK_CHEN_SHIFT)

/* THRSHLD_LSB (0x08): DCBLOCK[3:0] */
#define ADS_THRSHLD_DCBLK_MASK 0x000Fu

/* CHn_CFG: MUX[1:0] (0 = entradas, 1 = curto, 2/3 = sinais de teste DC) */
#define ADS_CH_MUX_MASK 0x0003u

#define ADS_ID_M04_HIGH 0x24
