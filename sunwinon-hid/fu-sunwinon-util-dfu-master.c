/**
 *****************************************************************************************
 *
 * @file dfu_master.c
 *
 * @brief  DFU master Implementation.
 *
 *****************************************************************************************
 * @attention
  #####Copyright (c) 2024 GOODIX
  All rights reserved.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are met:
  * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.
  * Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in the
    documentation and/or other materials provided with the distribution.
  * Neither the name of GOODIX nor the names of its contributors may be used
    to endorse or promote products derived from this software without
    specific prior written permission.

  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
  AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
  IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
  ARE DISCLAIMED. IN NO EVENT SHALL COPYRIGHT HOLDERS AND CONTRIBUTORS BE
  LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
  CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
  SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
  INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
  CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
  ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
  POSSIBILITY OF SUCH DAMAGE.
 *****************************************************************************************
 */

/*
 * INCLUDE FILES
 ****************************************************************************************
 */
#include "fu-sunwinon-util-dfu-master.h"
#include <fwupdplugin.h>
/*
 * DEFINES
 ****************************************************************************************
 */
#define CMD_FRAME_HEADER_L           0x44U    /**< CMD header low byte. */
#define CMD_FRAME_HEADER_H           0x47U    /**< CMD header high byte. */
#define GET_INFO                     0x01U    /**< Get info cmd. */
#define PROGRAM_START                0x23U    /**< Program start cmd. */
#define PROGRAM_FLASH                0x24U    /**< Program flash cmd. */
#define PROGRAM_END                  0x25U    /**< Program end cmd. */
#define SYSTEM_INFO                  0x27U    /**< System information cmd. */
#define DFU_MODE_SET                 0x41U    /**< Dfu mode set cmd. */
#define DFU_FW_INFO_GET              0x42U    /**< Dfu fw info get cmd. */

#define ACK_SUCCESS                  0x01U    /**< CMD ack success. */
#define ACK_ERROR                    0x02U    /**< CMD ack error. */

#define DFU_ERASE_REGION_NOT_ALIGNED 0x00U    /**< FW erase region not aligned. */
#define DFU_ERASE_START_SUCCESS      0x01U    /**< FW erase start success event. */
#define DFU_ERASE_SUCCESS            0x02U    /**< FW erase flash success event. */
#define DFU_ERASE_END_SUCCESS        0x03U    /**< FW erase end success event. */
#define DFU_ERASE_REGIONS_OVERLAP    0x04U    /**< FW erase regions overlap. */
#define DFU_ERASE_FAIL               0x05U    /**< FW erase flash fail event. */
#define DFU_ERASE_REGIONS_NOT_EXIST  0x06U    /**< FW erase regions not exist. */
#define FAST_DFU_FLASH_SUCCESS       0xFFU    /**< FW write flash success. */

#define FLASH_OP_SECTOR_SIZE         0x1000U  /**< Flash sector size. */
#define PATTERN_VALUE                0x4744U  /**< Pattern value. */

#define FW_SIGN_FLAG_OFFSET          72U      /**< Firmware sign flag offset. */
#define SIGN_FW_TYPE                 0x10U    /**< Sign Firmware Type. */
#define NORMAL_FW_TYPE               0x00U    /**< Normal Firmware Type. */

#define DFU_SIGN_LEN                         856U   /**< Firmware signature length. */
#define DFU_IMAGE_INFO_LEN                   48U    /**< Image information length. */

#define DFU_CMD_GET_SYSTEM_INFO_DATA_LEN     7U     /**< Get system information command data length. */
#define DFU_CMD_GET_SYSTEM_INFO_LEN_L_POS    5U     /**< Get system information command data length low byte position. */
#define DFU_CMD_GET_SYSTEM_INFO_LEN_H_POS    6U     /**< Get system information command length high byte position. */
#define DFU_CMD_MODE_SET_DATA_LEN            1U     /**< DFU mode set command data length. */
#define DFU_CMD_PRO_START_DATA_LEN           41U    /**< Program start command data length. */
#define DFU_CMD_PRO_END_DATA_LEN             5U     /**< Program end command data length. */
#define DFU_CMD_PRO_FLASH_HEAD_LEN           7U     /**< Program flash command header length. */
#define DFU_CMD_PRO_FLASH_LEN_L_POS          5U     /**< Program flash command data length low byte position. */
#define DFU_CMD_PRO_FLASH_LEN_H_POS          6U     /**< Program flash command data length high byte position. */
#define DFU_RSP_DFU_VERSION_POS              17U    /**< Get info command response DFU version position. */
#define DFU_RSP_SYS_INFO_OP_POS              1U     /**< Get system info command response operation position. */
#define DFU_RSP_SYS_INFO_DATA_POS            8U     /**< Get system info command response data position. */
#define DFU_RSP_RUN_POSITION_POS             5U     /**< Get firmware info command response firmware run position position. */
#define DFU_RSP_IMG_INFO_POS                 6U     /**< Get firmware info command response image info position. */
#define DFU_RSP_ERASE_POS                    6U     /**< Program start command response erased sector position in fast mode . */

#define DFU_FRAME_HRD_L_POS                  0U     /**< DFU frame header low byte position. */
#define DFU_FRAME_HRD_H_POS                  1U     /**< DFU frame header high byte position. */
#define DFU_FRAME_TYPE_L_POS                 2U     /**< DFU frame type low byte position. */
#define DFU_FRAME_TYPE_H_POS                 3U     /**< DFU frame type high byte position. */
#define DFU_FRAME_LEN_L_POS                  4U     /**< DFU frame length low byte position. */
#define DFU_FRAME_LEN_H_POS                  5U     /**< DFU frame length high byte position. */
#define DFU_FRAME_DATA_POS                   6U     /**< DFU frame data position. */

/*
 * ENUMERATIONS
 ****************************************************************************************
 */
/**@brief DFU master submachine state. */
typedef enum
{
    CHECK_FRAME_L_STATE = 0x00,
    CHECK_FRAME_H_STATE,
    RECEIVE_CMD_TYPE_L_STATE,
    RECEIVE_CMD_TYPE_H_STATE,
    RECEIVE_LEN_L_STATE,
    RECEIVE_LEN_H_STATE,
    RECEIVE_DATA_STATE,
    RECEIVE_CHECK_SUM_L_STATE,
    RECEIVE_CHECK_SUM_H_STATE,
} cmd_parse_state_t;

/*
 * STRUCTURES
 *****************************************************************************************
 */
/**@brief DFU master receive frame structure define. */
typedef struct
{
    uint16_t cmd_type;
    uint16_t data_len;
    uint8_t  data[DFU_RX_FRAME_MAX - DFU_FRAME_DATA_POS];
    uint16_t check_sum;
} receive_frame_t;

/*
 * LOCAL STATE (per-instance, heap-managed)
 ****************************************************************************************
 */
typedef struct {
    uint8_t           dfu_tx_buf[DFU_TX_FRAME_MAX];
    receive_frame_t   receive_frame;
    bool              cmd_receive_flag;
    uint16_t          receive_data_count;
    uint16_t          receive_check_sum;
    boot_info_t       boot_info;    /* Slave bootloader information */
    dfu_img_info_t    now_img_info; /* FW image information about the firmware to be upgraded */
#if DFU_BANK_MODE == DFU_MODE_COPY_UPGRADE
    dfu_img_info_t    app_info;     /* Image information in slave APP Info area */
#endif
    uint32_t          img_data_addr;
    uint32_t          all_check_sum;
    uint32_t          file_size;
    uint32_t          programed_size;
    bool              run_fw_flag;
    dfu_m_func_cfg_t  func_cfg;
#if DFU_ASYNC_TX_ENABLE
    uint16_t          once_size;
    uint16_t          sent_len;
    uint16_t          all_send_len;
#endif
    cmd_parse_state_t parse_state;
    bool              sec_flag;
    bool              new_version_flag;
#if DFU_BLE_ENABLE
    uint16_t          erase_sectors;
    uint8_t           ble_fast_send_cplt_flag;
    uint8_t           fast_dfu_mode;
#endif
    uint32_t          dfu_save_addr;  /* New FW save address in slave */
    uint32_t          dfu_timeout_start_time;
    bool              dfu_timeout_started;
} DfuMasterState;

/* Opaque instance type holding state */
struct FuDfuMaster {
    DfuMasterState state;
};

/* Map legacy identifiers to instance state via local alias S */
#define s_dfu_tx_buf              (S->dfu_tx_buf)
#define s_receive_frame           (S->receive_frame)
#define s_cmd_receive_flag        (S->cmd_receive_flag)
#define s_receive_data_count      (S->receive_data_count)
#define s_receive_check_sum       (S->receive_check_sum)
#define s_boot_info               (S->boot_info)
#define s_now_img_info            (S->now_img_info)
#if DFU_BANK_MODE == DFU_MODE_COPY_UPGRADE
#define s_app_info                (S->app_info)
#endif
#define s_img_data_addr           (S->img_data_addr)
#define s_all_check_sum           (S->all_check_sum)
#define s_file_size               (S->file_size)
#define s_programed_size          (S->programed_size)
#define s_run_fw_flag             (S->run_fw_flag)
#define s_p_func_cfg              (&S->func_cfg)
#if DFU_ASYNC_TX_ENABLE
#define s_once_size               (S->once_size)
#define s_sent_len                (S->sent_len)
#define s_all_send_len            (S->all_send_len)
#endif
#define s_parse_state             (S->parse_state)
#define s_sec_flag                (S->sec_flag)
#define s_new_version_flag        (S->new_version_flag)
#if DFU_BLE_ENABLE
#define s_erase_sectors           (S->erase_sectors)
#define s_ble_fast_send_cplt_flag (S->ble_fast_send_cplt_flag)
#define s_fast_dfu_mode           (S->fast_dfu_mode)
#endif
#define s_dfu_save_addr           (S->dfu_save_addr)
#define s_dfu_timeout_start_time  (S->dfu_timeout_start_time)
#define s_dfu_timeout_started     (S->dfu_timeout_started)

/*
 * GLOBAL VARIABLE DEFINITIONS
 ****************************************************************************************
 */

/*
 * LOCAL FUNCTION DEFINITIONS
 *****************************************************************************************
 */
/**
 *****************************************************************************************
 * @brief Function for transforming an array into a 32 digit unsigned number according to Little-Endian.
 *
 * @param[in] p_buf: Pointer to an array need to be transformed.
 *
 * @retval ::The result of transforming
 *****************************************************************************************
 */
static uint32_t dfu_le32toh(const void *buf)
{
    const uint8_t *u8ptr;
    uint32_t x;
    u8ptr = buf;
    x = u8ptr[0];
    x |= (uint32_t) u8ptr[1] << 8;
    x |= (uint32_t) u8ptr[2] << 16;
    x |= (uint32_t) u8ptr[3] << 24;
    return x;
}

/**
 *****************************************************************************************
 * @brief Function for transforming a 32 digit number into an array according to Little-Endian.
 *
 * @param[out] p_buf: Pointer to an array.
 * @param[in]  x:     The 32 digit number need to be transformed.
 *****************************************************************************************
 */
static void dfu_htole32(void *buf, uint32_t x)
{
    uint8_t *u8ptr;
    u8ptr = buf;
    u8ptr[0] = (uint8_t) x;
    u8ptr[1] = (uint8_t)(x >> 8);
    u8ptr[2] = (uint8_t)(x >> 16);
    u8ptr[3] = (uint8_t)(x >> 24);
}

/**
 *****************************************************************************************
 * @brief Function for getting updated firmware information.
 *
 * @param[in]  img_info: Pointer of firmware information
 *****************************************************************************************
 */
static void dfu_m_get_img_info(FuDfuMaster *self, dfu_img_info_t *img_info)
{
    DfuMasterState *S = &self->state;
    if (s_p_func_cfg->dfu_m_get_img_info != NULL)
    {
        s_p_func_cfg->dfu_m_get_img_info(s_p_func_cfg->user_data, img_info);
    }
}

/**
 *****************************************************************************************
 * @brief Get the firmware data to be upgraded.
 *
 * @param[in]  addr: Get data address.
 * @param[in]  data: Pointer of get data.
 * @param[in]  len: Get data length
 *****************************************************************************************
 */
static void dfu_m_get_img_data(FuDfuMaster *self, uint32_t addr, uint8_t *data, uint16_t len)
{
    DfuMasterState *S = &self->state;
    if (s_p_func_cfg->dfu_m_get_img_data != NULL)
    {
        s_p_func_cfg->dfu_m_get_img_data(s_p_func_cfg->user_data, addr, data, len);
    }
}

/**
 *****************************************************************************************
 * @brief Send data to slave.
 *
 * @param[in]  data: Pointer to data.
 * @param[in]  len: Length of data.
 *****************************************************************************************
 */
static void dfu_m_send_data(FuDfuMaster *self, uint8_t *data, uint16_t len)
{
    DfuMasterState *S = &self->state;
    if (s_p_func_cfg->dfu_m_send_data != NULL)
    {
        s_p_func_cfg->dfu_m_send_data(s_p_func_cfg->user_data, data, len);
    }
}

/**
 *****************************************************************************************
 * @brief DFU master event handler.
 *
 * @param[in]  event: DFU event.
 * @param[in]  progress: Firmware upgrade progress.
 *****************************************************************************************
 */
static void dfu_m_event_handler(FuDfuMaster *self, dfu_m_event_t event, uint8_t progress)
{
    DfuMasterState *S = &self->state;
    if (s_p_func_cfg->dfu_m_event_handler != NULL)
    {
        s_p_func_cfg->dfu_m_event_handler(s_p_func_cfg->user_data, event, progress);
    }
}

/**
 *****************************************************************************************
 * @brief Get the time in milliseconds for timeout.
 *
 * @retval The time in milliseconds.
 *****************************************************************************************
 */
static uint32_t dfu_m_get_time(FuDfuMaster *self)
{
    DfuMasterState *S = &self->state;
    if (s_p_func_cfg->dfu_m_get_time != NULL)
    {
        return s_p_func_cfg->dfu_m_get_time(s_p_func_cfg->user_data);
    }
    return 0;
}

/**
 *****************************************************************************************
 * @brief Check command validity.
 *
 *****************************************************************************************
 */
static void dfu_m_cmd_check(FuDfuMaster *self)
{
    DfuMasterState *S = &self->state;
    for (uint16_t i = 0; i < s_receive_frame.data_len; i++)
    {
        s_receive_check_sum += s_receive_frame.data[i];
    }

    if (s_receive_check_sum == s_receive_frame.check_sum)
    {
        s_cmd_receive_flag = true;
    }
    else
    {
        s_cmd_receive_flag = false;
        dfu_m_event_handler(self, FRAME_CHECK_ERROR, 0);
    }
}

/**
 *****************************************************************************************
 * @brief DFU master sends data to slave.
 *
 * @param[in]  len: Length of data.
 *****************************************************************************************
 */
static void dfu_m_send(FuDfuMaster *self, uint16_t len)
{
    DfuMasterState *S = &self->state;
#if DFU_ASYNC_TX_ENABLE
    s_all_send_len = len;
    if (len >= s_once_size)
    {
        s_sent_len = s_once_size;
    }
    else
    {
        s_sent_len = len;
    }
    dfu_m_send_data(self, s_dfu_tx_buf, s_sent_len);
#else
    dfu_m_send_data(self, s_dfu_tx_buf, len);
#endif
}

/**
 *****************************************************************************************
 * @brief Make frame and send to slave.
 *
 * @param[in]  data: Pointer to send data.
 * @param[in]  len: Length of data.
 * @param[in]  cmd_type: Commander type.
 *****************************************************************************************
 */
static void dfu_m_send_frame(FuDfuMaster *self, const uint8_t *p_data, uint16_t len, uint16_t cmd_type)
{
    DfuMasterState *S = &self->state;
   
    uint16_t i;
    uint16_t check_sum = 0;
    // printf("Send CMD Type: 0x%04X, Len: %d\n", cmd_type, len);
    s_dfu_tx_buf[DFU_FRAME_HRD_L_POS]  = CMD_FRAME_HEADER_L;
    s_dfu_tx_buf[DFU_FRAME_HRD_H_POS]  = CMD_FRAME_HEADER_H;
    s_dfu_tx_buf[DFU_FRAME_TYPE_L_POS] = (uint8_t)cmd_type;
    s_dfu_tx_buf[DFU_FRAME_TYPE_H_POS] = (uint8_t)(cmd_type >> 8);
    s_dfu_tx_buf[DFU_FRAME_LEN_L_POS]  = (uint8_t)len;
    s_dfu_tx_buf[DFU_FRAME_LEN_H_POS]  = (uint8_t)(len >> 8);

    for (i = DFU_FRAME_TYPE_L_POS; i < DFU_FRAME_DATA_POS; i++)
    {
        check_sum += s_dfu_tx_buf[i];
    }
    if (len > 0 && p_data != NULL) {
        GError *error = NULL;
        if (!fu_memcpy_safe(s_dfu_tx_buf,
                            sizeof(s_dfu_tx_buf),
                            DFU_FRAME_DATA_POS,
                            p_data,
                            len,
                            0,
                            len,
                            &error)) {
            g_warning("dfu: copy frame data failed: %s", error != NULL ? error->message : "unknown");
            g_clear_error(&error);
            return;
        }
    }
    for (i = 0; i < len; i++)
    {
        check_sum += s_dfu_tx_buf[DFU_FRAME_DATA_POS + i];
    }
    s_dfu_tx_buf[len + DFU_FRAME_DATA_POS] = (uint8_t)check_sum;
    s_dfu_tx_buf[len + DFU_FRAME_DATA_POS + 1U] = (uint8_t)(check_sum >> 8);
    dfu_m_send(self, len + DFU_FRAME_DATA_POS + 2U);
}

/**
 *****************************************************************************************
 * @brief Program slave flash.
 *
 * @param[in]  len: Length of data written to flash.
 *****************************************************************************************
 */
static void dfu_m_program_flash(FuDfuMaster *self, uint16_t len)
{
    DfuMasterState *S = &self->state;
    uint8_t data[DFU_ONCE_PROGRAM_LEN + DFU_CMD_PRO_FLASH_HEAD_LEN];
    s_programed_size += len;

    dfu_m_get_img_data(self, s_img_data_addr, &data[DFU_CMD_PRO_FLASH_HEAD_LEN], len);
    for (uint32_t i = 0; i < len; i++)
    {
        s_all_check_sum += data[i + DFU_CMD_PRO_FLASH_HEAD_LEN];
    }
    data[0] = 0x01U; // Write flash base on image Info

    dfu_htole32(&data[1], s_dfu_save_addr);

    data[DFU_CMD_PRO_FLASH_LEN_L_POS] = (uint8_t)len;
    data[DFU_CMD_PRO_FLASH_LEN_H_POS] = (uint8_t)(len >> 8);

    dfu_m_send_frame(self, data, len + DFU_CMD_PRO_FLASH_HEAD_LEN, PROGRAM_FLASH);
    s_dfu_save_addr += len;
    s_img_data_addr += len;
}

/**
 *****************************************************************************************
 * @brief Program slave flash in fast mode.
 * Note: Fast mode can be used in BLE mode.
 *****************************************************************************************
 */
#if DFU_BLE_ENABLE
static void dfu_m_fast_program_flash(FuDfuMaster *self)
{
    DfuMasterState *S = &self->state;
    uint16_t remain;
    uint16_t i = 0U;
    uint8_t progress = 0U;
    while (s_programed_size != s_file_size)
    {
        if ((s_ble_fast_send_cplt_flag != 0U) || (s_programed_size == 0U))
        {
            s_ble_fast_send_cplt_flag = 0U;

            dfu_m_get_img_data(self, s_img_data_addr, &s_dfu_tx_buf[0], s_once_size);

            if ((s_programed_size + s_once_size) > s_file_size)
            {
                remain = (uint16_t)(s_file_size - s_programed_size);
                dfu_m_send(self, remain);
                for (i = 0U; i < remain; i++)
                {
                    s_all_check_sum += s_dfu_tx_buf[i];
                }
                s_programed_size += remain;
            }
            else
            {
                s_programed_size += s_once_size;
                dfu_m_send(self, s_once_size);
                for (i = 0U; i < s_once_size; i++)
                {
                    s_all_check_sum += s_dfu_tx_buf[i];
                }
            }

            progress = (uint8_t)((s_programed_size * 100U) / s_file_size);
            dfu_m_event_handler(self, FAST_DFU_PRO_FLASH_SUCCESS, progress);
            s_img_data_addr += s_once_size;
        }
    }
}
#endif

/**
 *****************************************************************************************
 * @brief Function for start update firmware.
 *
 * @param[in]  security: Upgrade firmware is encrypted?.
 * @param[in]  run_fw: Whether to run the firmware immediately after the upgrade.
 *****************************************************************************************
 */
static void dfu_m_program_start(FuDfuMaster *self, bool security, bool run_fw)
{
    DfuMasterState *S = &self->state;
    uint8_t data[DFU_CMD_PRO_START_DATA_LEN];
    uint32_t bin_size;
    uint32_t tail_size;
    uint32_t fw_sign_flag0 = 0;
    uint32_t fw_sign_flag1 = 0;
    uint32_t flag_addr;
    uint32_t bootloader_end;
#if DFU_BANK_MODE == DFU_MODE_COPY_UPGRADE
    uint32_t bank0_fw_end;
#endif
    DFU_MASTER_LOG(__FUNCTION__);
    s_run_fw_flag = run_fw;
    /* Use new firmware load address from image info as master-side base */
    /* This avoids relying on a global get_fw_save_addr() symbol. */
    /* dfu_m_get_img_info fills s_now_img_info before this usage. */
    s_all_check_sum = 0U;
    s_programed_size = 0U;

    data[0] = 0;
    dfu_m_get_img_info(self, &s_now_img_info);
    s_img_data_addr = s_now_img_info.boot_info.load_addr;
    if ((s_now_img_info.pattern != PATTERN_VALUE) || \
       ((s_now_img_info.boot_info.load_addr % FLASH_OP_SECTOR_SIZE) != 0U))
    {
        dfu_m_event_handler(self, IMG_INFO_CHECK_FAIL, 0);
        return;
    }

#if DFU_GET_FW_SAVE_ADDR_METHOD == GET_SAVE_ADDR_BY_NEW_FW
    s_dfu_save_addr = s_now_img_info.boot_info.load_addr;
#elif DFU_GET_FW_SAVE_ADDR_METHOD == GET_SAVE_ADDR_BY_USER
    s_now_img_info.boot_info.load_addr = DFU_FW_SAVE_ADDR;
    s_dfu_save_addr = DFU_FW_SAVE_ADDR;
#else
    s_now_img_info.boot_info.load_addr = s_dfu_save_addr;
#endif

    bin_size = s_now_img_info.boot_info.bin_size + DFU_IMAGE_INFO_LEN;
    tail_size = DFU_IMAGE_INFO_LEN;
    if (security)//security mode
    {
        bin_size += DFU_SIGN_LEN;
        tail_size += DFU_SIGN_LEN;
    }
    else
    {
        flag_addr = s_img_data_addr + bin_size;
        dfu_m_get_img_data(self, flag_addr, (uint8_t*)&fw_sign_flag0, (uint16_t)sizeof(fw_sign_flag0));
        flag_addr = s_img_data_addr + bin_size + FW_SIGN_FLAG_OFFSET;
        dfu_m_get_img_data(self, flag_addr, (uint8_t*)&fw_sign_flag1, (uint16_t)sizeof(fw_sign_flag1));
        if (((fw_sign_flag0 == DFU_FW_ENC_OR_SIGN_PATTERN)) && (fw_sign_flag1 == DFU_FW_SIGN_PATTERN))
        {
            bin_size += DFU_SIGN_LEN;
            tail_size += DFU_SIGN_LEN;
            data[0] = SIGN_FW_TYPE;
        }
        else
        {
            data[0] = NORMAL_FW_TYPE;
        }
    }

    // the new FW cannot overlap with app bootloder
    bootloader_end = s_boot_info.load_addr + s_boot_info.bin_size + tail_size;
    if (s_dfu_save_addr <= (bootloader_end))
    {
        dfu_m_event_handler(self, DFU_FW_SAVE_ADDR_CONFLICT, 0);
        return;
    }

#if DFU_BANK_MODE == DFU_MODE_COPY_UPGRADE
    // the new FW cannot overlap with bank0 FW
    bank0_fw_end = s_app_info.boot_info.load_addr + s_app_info.boot_info.bin_size + tail_size;
    if (s_dfu_save_addr <= bank0_fw_end)
    {
        dfu_m_event_handler(self, DFU_FW_SAVE_ADDR_CONFLICT, 0);
        return;
    }
#endif
    s_file_size = bin_size;
#if DFU_BLE_ENABLE
    data[0] |= s_fast_dfu_mode;
#endif
    {
        GError *error = NULL;
        if (!fu_memcpy_safe(data,
                            sizeof(data),
                            1,
                            (const guint8 *)&s_now_img_info,
                            sizeof(s_now_img_info),
                            0,
                            sizeof(s_now_img_info),
                            &error)) {
            g_warning("dfu: copy start info failed: %s", error != NULL ? error->message : "unknown");
            g_clear_error(&error);
            return;
        }
    }
    dfu_m_send_frame(self, data, DFU_CMD_PRO_START_DATA_LEN, PROGRAM_START);
}

static void dfu_m_get_info(FuDfuMaster *self)
{
    DFU_MASTER_LOG(__FUNCTION__);
    dfu_m_send_frame(self, NULL, 0, GET_INFO);
    g_debug("DFU Master Get Info Sent");
}

static void dfu_m_dfu_mode_set(FuDfuMaster *self, uint8_t dfu_mode)
{
    DFU_MASTER_LOG(__FUNCTION__);
    dfu_m_send_frame(self, &dfu_mode, DFU_CMD_MODE_SET_DATA_LEN, DFU_MODE_SET);
}

static void dfu_m_dfu_fw_info_get(FuDfuMaster *self)
{
    DFU_MASTER_LOG(__FUNCTION__);
    dfu_m_send_frame(self, NULL, 0, DFU_FW_INFO_GET);
}

static void dfu_m_system_info_get(FuDfuMaster *self)
{
    uint8_t data[DFU_CMD_GET_SYSTEM_INFO_DATA_LEN];
    uint32_t addr;
    DFU_MASTER_LOG(__FUNCTION__);
    // read
    data[0] = 0x00;
    // address
    addr = DFU_SLAVE_FLASH_START_ADDR;
    dfu_htole32(&data[1], addr);
    //length
    data[DFU_CMD_GET_SYSTEM_INFO_LEN_L_POS] = DFU_IMAGE_INFO_LEN;
    data[DFU_CMD_GET_SYSTEM_INFO_LEN_H_POS] = 0U;

    dfu_m_send_frame(self, data, DFU_CMD_GET_SYSTEM_INFO_DATA_LEN, SYSTEM_INFO);
}

static void dfu_m_program_end(FuDfuMaster *self)
{
    DfuMasterState *S = &self->state;
    uint8_t data[DFU_CMD_PRO_END_DATA_LEN];
    DFU_MASTER_LOG(__FUNCTION__);
    data[0] = (uint8_t)s_run_fw_flag;
    dfu_htole32(&data[1], s_all_check_sum);
    dfu_m_send_frame(self, data, DFU_CMD_PRO_END_DATA_LEN, PROGRAM_END);
}

/**
 *****************************************************************************************
 * @brief Function for getting security mode.
 * @return Result of security mode.
 *****************************************************************************************
 */
static bool dfu_m_get_sec_flag(FuDfuMaster *self)
{
    DfuMasterState *S = &self->state;
    return s_sec_flag;
}

/**
 *****************************************************************************************
 * @brief DFU timeout schedule. If no response is received for a long time, a timeout will occur.
 *****************************************************************************************
 */
static void dfu_timeout_schedule(FuDfuMaster *self)
{
    DfuMasterState *S = &self->state;
    if (!s_dfu_timeout_started)
    {
        return;
    }

    if ((dfu_m_get_time(self) - s_dfu_timeout_start_time) > DFU_ACK_WAIT_TIMEOUT)
    {
        s_dfu_timeout_started = false;
        dfu_m_event_handler(self, DFU_ACK_TIMEOUT, 0);
    }
}

/*
 * GLOBAL FUNCTION DEFINITIONS
 *****************************************************************************************
 */
uint32_t dfu_m_get_program_size(FuDfuMaster *self)
{
    DfuMasterState *S = &self->state;
    return s_programed_size;
}

#if DFU_ASYNC_TX_ENABLE
void dfu_m_send_data_cmpl_process(FuDfuMaster *self)
{
    DfuMasterState *S = &self->state;
    uint16_t remain = s_all_send_len - s_sent_len;

    if (remain >= s_once_size)
    {
        dfu_m_send_data(self, &s_dfu_tx_buf[s_sent_len], s_once_size);
        s_sent_len += s_once_size;
    }
    else if (remain > 0U)
    {
        dfu_m_send_data(self, &s_dfu_tx_buf[s_sent_len], remain);
        s_sent_len += remain;
    }
    else
    {
        // Nothing to do
    }
}

#if DFU_BLE_ENABLE
void dfu_m_fast_send_data_cmpl_process(FuDfuMaster *self)
{
    DfuMasterState *S = &self->state;
    s_ble_fast_send_cplt_flag = 1;
}
#endif /* DFU_BLE_ENABLE */

#endif /* DFU_ASYNC_TX_ENABLE */

void dfu_m_cmd_parse(FuDfuMaster *self, const uint8_t* data, uint16_t len)
{
    DfuMasterState *S = &self->state;
    uint16_t i = 0;

    if (!s_cmd_receive_flag)
    {
        for (i = 0; i < len; i++)
        {
            switch (s_parse_state)
            {
                case CHECK_FRAME_L_STATE:
                    s_receive_check_sum = 0;
                    if (data[i] == CMD_FRAME_HEADER_L)
                    {
                        s_parse_state = CHECK_FRAME_H_STATE;
                    }
                    break;

                case CHECK_FRAME_H_STATE:
                    if (data[i] == CMD_FRAME_HEADER_H)
                    {
                        s_parse_state = RECEIVE_CMD_TYPE_L_STATE;
                    }
                    else if (data[i] == CMD_FRAME_HEADER_L)
                    {
                        s_parse_state = CHECK_FRAME_H_STATE;
                    }
                    else
                    {
                        s_parse_state = CHECK_FRAME_L_STATE;
                    }
                    break;

                case RECEIVE_CMD_TYPE_L_STATE:
                    s_receive_frame.cmd_type = data[i];
                    s_receive_check_sum += data[i];
                    s_parse_state = RECEIVE_CMD_TYPE_H_STATE;
                    break;

                case RECEIVE_CMD_TYPE_H_STATE:
                    s_receive_frame.cmd_type |= ((uint16_t)data[i] << 8);
                    s_receive_check_sum += data[i];
                    s_parse_state = RECEIVE_LEN_L_STATE;
                    break;

                case RECEIVE_LEN_L_STATE:
                    s_receive_frame.data_len = data[i];
                    s_receive_check_sum += data[i];
                    s_parse_state = RECEIVE_LEN_H_STATE;
                    break;

                case RECEIVE_LEN_H_STATE:
                    s_receive_frame.data_len |= ((uint16_t)data[i] << 8);
                    s_receive_check_sum += data[i];
                    if (s_receive_frame.data_len == 0U)
                    {
                        s_parse_state = RECEIVE_CHECK_SUM_L_STATE;
                    }
                    else if (s_receive_frame.data_len >= DFU_RX_FRAME_MAX)
                    {
                        s_parse_state = CHECK_FRAME_L_STATE;
                    }
                    else
                    {
                        s_receive_data_count = 0;
                        s_parse_state = RECEIVE_DATA_STATE;
                    }
                    break;

                case RECEIVE_DATA_STATE:
                    s_receive_frame.data[s_receive_data_count] = data[i];
                    if (++s_receive_data_count == s_receive_frame.data_len)
                    {
                        s_parse_state = RECEIVE_CHECK_SUM_L_STATE;
                    }
                    break;

                case RECEIVE_CHECK_SUM_L_STATE:
                    s_receive_frame.check_sum = data[i];
                    s_parse_state = RECEIVE_CHECK_SUM_H_STATE;
                    break;

                case RECEIVE_CHECK_SUM_H_STATE:
                    s_receive_frame.check_sum |= ((uint16_t)data[i] << 8);
                    s_parse_state = CHECK_FRAME_L_STATE;
                    dfu_m_cmd_check(self);
                    break;

                default:
                    s_parse_state = CHECK_FRAME_L_STATE;
                    break;
            }
        }
    }
}

FuDfuMaster *dfu_m_new(const dfu_m_func_cfg_t *dfu_m_func_cfg, uint16_t once_send_size)
{
    FuDfuMaster *self;
    DfuMasterState *S;
    g_return_val_if_fail(dfu_m_func_cfg != NULL, NULL);
    self = g_new0(FuDfuMaster, 1);
    S = &self->state;
#if DFU_BLE_ENABLE
    s_fast_dfu_mode = FAST_DFU_MODE_DISABLE;
#endif
    s_parse_state = CHECK_FRAME_L_STATE;
#if DFU_ASYNC_TX_ENABLE
    if (once_send_size != 0U)
    {
        s_once_size = once_send_size;
    }
#endif
    if (dfu_m_func_cfg != NULL)
    {
        /* copy function table to local managed state */
        S->func_cfg = *dfu_m_func_cfg;
    }
    return self;
}

void dfu_m_start(FuDfuMaster *self)
{
    DfuMasterState *S = &self->state;
    g_debug("DFU Master Start");
    dfu_m_get_info(self);
    s_dfu_timeout_started = true;
    s_dfu_timeout_start_time = dfu_m_get_time(self);
}

void dfu_m_parse_state_reset(FuDfuMaster *self)
{
    DfuMasterState *S = &self->state;
    s_parse_state = CHECK_FRAME_L_STATE;
    s_cmd_receive_flag   = false;
    s_receive_data_count = 0;
    s_receive_check_sum  = 0;
    s_dfu_timeout_started = false;
}

void dfu_m_free(FuDfuMaster *self)
{
    g_free(self);
}

#if DFU_BLE_ENABLE
void dfu_m_fast_dfu_mode_set(FuDfuMaster *self, uint8_t setting)
{
    DfuMasterState *S = &self->state;
    s_fast_dfu_mode = setting;
}

uint8_t dfu_m_fast_dfu_mode_get(FuDfuMaster *self)
{
    DfuMasterState *S = &self->state;
    return s_fast_dfu_mode;
}
#endif

void dfu_m_schedule(FuDfuMaster *self, dfu_m_rev_cmd_cb_t rev_cmd_cb)
{
    DfuMasterState *S = &self->state;
    uint8_t progress = 0;
#if DFU_BLE_ENABLE
    uint16_t erased_sectors = 0;
#endif
    if (s_cmd_receive_flag)
    {
        if (NULL != rev_cmd_cb)
        {
            rev_cmd_cb();
        }

        if (s_dfu_timeout_started)
        {
            s_dfu_timeout_start_time = dfu_m_get_time(self);
        }

        switch (s_receive_frame.cmd_type)
        {
            case GET_INFO:
                s_dfu_save_addr = 0;
                if (s_receive_frame.data[0] == ACK_SUCCESS)
                {
                    if (s_receive_frame.data[DFU_RSP_DFU_VERSION_POS] == DFU_VERSION)
                    {
                        s_new_version_flag = true; // new dfu version
                    }
                    else
                    {
                        s_new_version_flag = false; // old dfu version
                    }
                    dfu_m_system_info_get(self);
                }
                else
                {
                    dfu_m_event_handler(self, GET_INFO_FAIL, 0);
                }
                break;

            case SYSTEM_INFO:
                if (s_receive_frame.data[0] == ACK_SUCCESS)
                {
                    // security mode
                    if (0U != (s_receive_frame.data[DFU_RSP_SYS_INFO_OP_POS] & 0xF0U))
                    {
                        s_sec_flag = true;
                    }
                    else
                    {
                        s_sec_flag = false;
                    }
                    {
                        GError *error = NULL;
                        if (!fu_memcpy_safe((guint8 *)&s_boot_info,
                                            sizeof(s_boot_info),
                                            0,
                                            s_receive_frame.data,
                                            s_receive_frame.data_len,
                                            DFU_RSP_SYS_INFO_DATA_POS,
                                            sizeof(boot_info_t),
                                            &error)) {
                            g_warning("dfu: copy system info failed: %s", error != NULL ? error->message : "unknown");
                            g_clear_error(&error);
                            return;
                        }
                    }
                    if (s_new_version_flag)
                    {
                        dfu_m_dfu_fw_info_get(self);
                    }
                }
                break;

            case DFU_FW_INFO_GET:
                if (s_receive_frame.data[0] == ACK_SUCCESS)
                {
                    uint32_t wait_time;
                    uint32_t start_time;
                #if DFU_GET_FW_SAVE_ADDR_METHOD == GET_SAVE_ADDR_BY_SLAVE
                    s_dfu_save_addr = dfu_le32toh(&s_receive_frame.data[1]);
                #endif

                #if DFU_BANK_MODE == DFU_MODE_COPY_UPGRADE
                    {
                        GError *error = NULL;
                        if (!fu_memcpy_safe((guint8 *)&s_app_info,
                                            sizeof(s_app_info),
                                            0,
                                            s_receive_frame.data,
                                            s_receive_frame.data_len,
                                            DFU_RSP_IMG_INFO_POS,
                                            sizeof(dfu_img_info_t),
                                            &error)) {
                            g_warning("dfu: copy app info failed: %s", error != NULL ? error->message : "unknown");
                            g_clear_error(&error);
                            return;
                        }
                    }
                #endif

                    dfu_m_dfu_mode_set(self, DFU_BANK_MODE);

                    // The command DFU_MODE_SET has no response. Wait at least 100ms before sending the next command.
                    wait_time = 100U;
                    if (s_receive_frame.data[DFU_RSP_RUN_POSITION_POS])
                    {
                    // In DFU_MODE_NON_COPY_UPGRADE mode, if slave run in APP, slave need reset and run app bootloder
                    #if DFU_BANK_MODE == DFU_MODE_NON_COPY_UPGRADE
                        wait_time = DFU_SLAVE_RESET_TIME;
                    #endif
                    }
                    start_time = dfu_m_get_time(self);
                    while ((dfu_m_get_time(self) - start_time) < wait_time)
                    {
                        // Wait for slave to be ready
                    }
                    dfu_m_program_start(self, dfu_m_get_sec_flag(self), true); // run new fw after DFU
                }
                else
                {
                    // error
                    DFU_MASTER_LOG("DFU_FW_INFO_GET ERROR");
                }
                break;

            case PROGRAM_START:
                if (s_receive_frame.data[0] == ACK_SUCCESS)
                {
                #if !DFU_BLE_ENABLE
                    dfu_m_program_flash(self, DFU_ONCE_PROGRAM_LEN);
                    dfu_m_event_handler(self, PRO_START_SUCCESS, 0);
                #else
                    if (FAST_DFU_MODE_DISABLE == s_fast_dfu_mode)
                    {
                        dfu_m_program_flash(self, DFU_ONCE_PROGRAM_LEN);
                        dfu_m_event_handler(self, PRO_START_SUCCESS, 0);
                    }
                    else if (FAST_DFU_MODE_ENABLE == s_fast_dfu_mode)
                    {
                        switch (s_receive_frame.data[1])
                        {
                            case DFU_ERASE_START_SUCCESS:
                                s_erase_sectors  = (uint16_t)(s_receive_frame.data[DFU_RSP_ERASE_POS]);
                                s_erase_sectors |= (((uint16_t)s_receive_frame.data[DFU_RSP_ERASE_POS + 1] << 8) & 0xff00U);
                                dfu_m_event_handler(self, ERASE_START_SUCCESS, 0);
                                break;

                            case DFU_ERASE_SUCCESS:
                                erased_sectors = (uint16_t)(s_receive_frame.data[DFU_RSP_ERASE_POS]);
                                erased_sectors |= (((uint16_t)s_receive_frame.data[DFU_RSP_ERASE_POS + 1] << 8) & 0xff00U);
                                progress = (uint8_t)((erased_sectors * 100U) / s_erase_sectors);
                                dfu_m_event_handler(self, ERASE_SUCCESS, progress);
                                break;

                            case DFU_ERASE_END_SUCCESS:
                                dfu_m_event_handler(self, ERASE_END_SUCCESS, 0);
                                dfu_m_fast_program_flash(self);
                                break;

                            case DFU_ERASE_REGION_NOT_ALIGNED:
                                dfu_m_event_handler(self, ERASE_REGION_NOT_ALIGNED, 0);
                                break;

                            case DFU_ERASE_REGIONS_OVERLAP:
                                dfu_m_event_handler(self, ERASE_REGION_OVERLAP, 0);
                                break;

                            case DFU_ERASE_FAIL:
                                dfu_m_event_handler(self, ERASE_FLASH_FAIL, 0);
                                break;

                            case DFU_ERASE_REGIONS_NOT_EXIST:
                                dfu_m_event_handler(self, ERASE_REGION_NOT_EXIST, 0);
                                break;

                            default:
                                // Nothing to do
                                break;
                        }
                    }
                    else
                    {
                        // Nothing to do
                    }
                #endif /* DFU_BLE_ENABLE */
                }
                else
                {
                    dfu_m_event_handler(self, PRO_START_ERROR, 0);
                }
                break;

            case PROGRAM_FLASH:
                if (s_receive_frame.data[0] == ACK_SUCCESS)
                {
                    progress = (uint8_t)((s_programed_size * 100U) / s_file_size);
                    dfu_m_event_handler(self, PRO_FLASH_SUCCESS, progress);
                    if (s_programed_size == s_file_size)
                    {
                        dfu_m_program_end(self);
                    }
                    else if ((s_programed_size + DFU_ONCE_PROGRAM_LEN) > s_file_size)
                    {
                        dfu_m_program_flash(self, (uint16_t)(s_file_size - s_programed_size));
                    }
                    else
                    {
                        dfu_m_program_flash(self, DFU_ONCE_PROGRAM_LEN);
                    }
                }
                else
                {
                    dfu_m_event_handler(self, PRO_FLASH_FAIL, progress);
                }
                break;

            case PROGRAM_END:
                if (s_receive_frame.data[0] == ACK_SUCCESS)
                {
                #if DFU_BLE_ENABLE
                    if (s_fast_dfu_mode == FAST_DFU_MODE_ENABLE)
                    {
                        uint32_t check_sum = dfu_le32toh(&s_receive_frame.data[1]);
                        if (check_sum == s_all_check_sum)
                        {
                            s_dfu_timeout_started = false;
                            dfu_m_event_handler(self, PRO_END_SUCCESS, 0);
                        }
                        else
                        {
                            s_dfu_timeout_started = false;
                            dfu_m_event_handler(self, PRO_END_FAIL, 0);
                        }
                    }
                    else if (s_fast_dfu_mode == FAST_DFU_MODE_DISABLE)
                    {
                        s_dfu_timeout_started = false;
                        dfu_m_event_handler(self, PRO_END_SUCCESS, 0);
                    }
                    else
                    {
                        // Nothing to do
                    }
                #else
                    s_dfu_timeout_started = false;
                    dfu_m_event_handler(self, PRO_END_SUCCESS, 0);
                #endif /* DFU_BLE_ENABLE */
                }
                else
                {
                    dfu_m_event_handler(self, PRO_END_FAIL, 0);
                }
                break;
            #if DFU_BLE_ENABLE
            case FAST_DFU_FLASH_SUCCESS:

                if (s_receive_frame.data[0] == ACK_SUCCESS)
                {
                    s_receive_frame.data[0] = (uint8_t)s_run_fw_flag;
                    dfu_htole32(&s_receive_frame.data[1], s_all_check_sum);
                    dfu_m_send_frame(self, s_receive_frame.data, DFU_CMD_PRO_END_DATA_LEN, PROGRAM_END);
                }
                else
                {
                    dfu_m_event_handler(self, FAST_DFU_FLASH_FAIL, 0);
                }
                break;
           #endif

            default:
                // Nothing to do
                break;
        }

        s_cmd_receive_flag = false;
    }

    dfu_timeout_schedule(self);
}
