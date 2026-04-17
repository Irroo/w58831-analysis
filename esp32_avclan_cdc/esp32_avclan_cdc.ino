/*
 * Toyota AVC-LAN CD Changer Emulator for ESP32
 * 
 * Emulates a Toyota CD Changer (address 0x360) on the AVC-LAN bus
 * to enable AUX input on Toyota head units (W58831 and similar).
 *
 * Based on protocol research from:
 * - AVCLAN-Mockingboard by Allen Hill (GPLv3)
 * - softservice.com.pl by Marcin Slonicki (SLONIU)
 * - pop.fsck.pl by Maciej Grela
 *
 * Hardware:
 *   ESP32 GPIO 16 = AVC-LAN BUS+ read (via voltage divider)
 *   ESP32 GPIO 17 = AVC-LAN BUS+ drive (via 100 ohm resistor)
 *   ESP32 GPIO 4  = ACC detect (optional)
 *
 * License: GPLv3
 */

#include <Arduino.h>

// ============================================================================
// PIN DEFINITIONS
// ============================================================================
#define AVC_PIN_RX      16    // Read bus state (input, analog comparator)
#define AVC_PIN_TX      17    // Drive bus (output)
#define ACC_PIN         4     // ACC line detect (optional)
#define LED_PIN         2     // Onboard LED

// ============================================================================
// AVC-LAN PROTOCOL CONSTANTS
// ============================================================================

// Bus state: logical 1 = floating (idle), logical 0 = driven
#define BUS_IDLE()      (digitalRead(AVC_PIN_RX) == LOW)   // No differential = idle
#define BUS_ACTIVE()    (digitalRead(AVC_PIN_RX) == HIGH)  // Differential present

// Bit timing in microseconds
#define BIT_LENGTH          39    // Nominal bit length
#define BIT1_LOGIC0_US      20    // Bit '1': 20us driven
#define BIT1_LOGIC1_US      19    // Bit '1': 19us floating  
#define BIT0_LOGIC0_US      32    // Bit '0': 32us driven
#define BIT0_LOGIC1_US      7     // Bit '0': 7us floating
#define STARTBIT_LOGIC0_US  169   // Start bit: 169us driven
#define STARTBIT_LOGIC1_US  20    // Start bit: 20us floating
#define READ_THRESHOLD_US   26    // Threshold: < 26us = bit 1, >= 26us = bit 0

// ============================================================================
// AVC-LAN ADDRESSES
// ============================================================================
#define ADDR_HEAD_UNIT_1    0x160
#define ADDR_HEAD_UNIT_2    0x190
#define ADDR_CD_CH1         0x360   // We emulate this
#define ADDR_CD_CH2         0x240
#define ADDR_BROADCAST      0xFFF
#define ADDR_GROUP1         0x1FF

// ============================================================================
// LOGICAL DEVICE IDS
// ============================================================================
#define DEV_COMM_CTRL       0x01
#define DEV_COMM_V1         0x11
#define DEV_COMM_V2         0x12
#define DEV_CMD_SW          0x25
#define DEV_STATUS          0x31
#define DEV_CD_CHANGER      0x63

// ============================================================================
// PROTOCOL COMMANDS
// ============================================================================
#define CMD_LIST_FUNC_REQ       0x00
#define CMD_LIST_FUNC_RESP      0x10
#define CMD_RESTART_LAN         0x01
#define CMD_LANCHECK_END_REQ    0x08
#define CMD_LANCHECK_END_RESP   0x18
#define CMD_LANCHECK_SCAN_REQ   0x0A
#define CMD_LANCHECK_SCAN_RESP  0x1A
#define CMD_LANCHECK_REQ        0x0C
#define CMD_LANCHECK_RESP       0x1C
#define CMD_PING_REQ            0x20
#define CMD_PING_RESP           0x30

#define CMD_ENABLE_FUNC_REQ     0x42
#define CMD_ENABLE_FUNC_RESP    0x52
#define CMD_DISABLE_FUNC_REQ    0x43
#define CMD_DISABLE_FUNC_RESP   0x53
#define CMD_ADVERTISE_FUNC      0x45
#define CMD_GENERAL_QUERY       0x46

#define CMD_REQUEST_REPORT      0xE0
#define CMD_REQUEST_REPORT2     0xE2
#define CMD_REQUEST_LOADER2     0xE4
#define CMD_REPORT              0xF1
#define CMD_REPORT2             0xF2

// CD states
#define CD_OPEN             0x01
#define CD_ERR1             0x02
#define CD_SEEKING          0x08
#define CD_PLAYBACK         0x10
#define CD_SEEKING_TRACK    0x20
#define CD_LOADING          0x80

// ============================================================================
// DATA STRUCTURES
// ============================================================================

#define MAX_MSG_LEN 32

typedef struct {
    uint8_t  broadcast;       // 0 = broadcast, 1 = unicast
    uint16_t controller_addr; // sender
    uint16_t peripheral_addr; // receiver
    uint8_t  control;
    uint8_t  length;
    uint8_t  data[MAX_MSG_LEN];
} avclan_frame_t;

typedef struct {
    uint8_t cd_loaded;     // bitmask: bit0=cd1, bit1=cd2, ...
    uint8_t state;
    uint8_t disc;
    uint8_t track;
    uint8_t mins;          // BCD format
    uint8_t secs;          // BCD format
    uint8_t play_mode;     // 0=normal, 2=disc_rand, 4=rand, 8=disc_rep, 10=rep
    uint8_t flags2;
} cd_status_t;

// ============================================================================
// GLOBALS
// ============================================================================

static cd_status_t cd_status;
static volatile bool is_playing = false;
static volatile bool bus_muted = true;  // Start muted until initialized
static unsigned long last_status_time = 0;
static unsigned long last_plug_time = 0;
static bool registered = false;
static bool enabled = false;

// Interrupt safety
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

// ============================================================================
// LOW-LEVEL BUS OPERATIONS
// ============================================================================

// Drive the bus to logical 0 (active/driven state)
static inline void IRAM_ATTR bus_drive() {
    GPIO.out_w1ts = (1 << AVC_PIN_TX);  // Set GPIO high = drive bus
}

// Release the bus to logical 1 (idle/floating state)
static inline void IRAM_ATTR bus_release() {
    GPIO.out_w1tc = (1 << AVC_PIN_TX);  // Set GPIO low = release bus
}

// Read bus state: true if bus is being driven (logical 0 on IEBus)
static inline bool IRAM_ATTR bus_is_active() {
    return (GPIO.in >> AVC_PIN_RX) & 1;
}

// Precise microsecond delay using ESP32 cycle counter
static inline void IRAM_ATTR delay_us_precise(uint32_t us) {
    uint32_t start = esp_timer_get_time();
    while ((esp_timer_get_time() - start) < us) {}
}

// ============================================================================
// BIT-LEVEL OPERATIONS
// ============================================================================

void IRAM_ATTR send_start_bit() {
    bus_drive();
    delay_us_precise(STARTBIT_LOGIC0_US);
    bus_release();
    delay_us_precise(STARTBIT_LOGIC1_US);
}

void IRAM_ATTR send_bit_1() {
    bus_drive();
    delay_us_precise(BIT1_LOGIC0_US);
    bus_release();
    delay_us_precise(BIT1_LOGIC1_US);
}

void IRAM_ATTR send_bit_0() {
    bus_drive();
    delay_us_precise(BIT0_LOGIC0_US);
    bus_release();
    delay_us_precise(BIT0_LOGIC1_US);
}

void IRAM_ATTR send_bit(uint8_t bit) {
    if (bit) send_bit_1();
    else send_bit_0();
}

// Send parity bit
void IRAM_ATTR send_parity(uint8_t parity) {
    send_bit(parity & 1);
}

// Send ACK bit (as receiver - we drive bus to ack)
void IRAM_ATTR send_ack() {
    // Wait for controller to start ACK window
    uint32_t start = esp_timer_get_time();
    while (!bus_is_active()) {
        if ((esp_timer_get_time() - start) > BIT_LENGTH * 2) return;
    }
    bus_drive();
    delay_us_precise(BIT0_LOGIC0_US);
    bus_release();
    delay_us_precise(BIT0_LOGIC1_US);
}

// Read ACK from peripheral (as sender)
bool IRAM_ATTR read_ack() {
    bus_drive();
    delay_us_precise(BIT1_LOGIC0_US);
    bus_release();
    
    // Wait and check if peripheral extends the driven period
    uint32_t start = esp_timer_get_time();
    delay_us_precise(5);
    
    bool acked = bus_is_active();
    
    // Wait for bit to finish
    while (bus_is_active()) {
        if ((esp_timer_get_time() - start) > BIT_LENGTH * 2) break;
    }
    return acked;
}

// Read a single bit from the bus
// Returns bit value (0 or 1), -1 on timeout
int8_t IRAM_ATTR read_bit() {
    // Wait for bus to become active (start of bit)
    uint32_t start = esp_timer_get_time();
    while (!bus_is_active()) {
        if ((esp_timer_get_time() - start) > BIT_LENGTH * 3) return -1;
    }
    
    // Measure how long bus stays active
    start = esp_timer_get_time();
    while (bus_is_active()) {
        if ((esp_timer_get_time() - start) > BIT_LENGTH * 2) return -1;
    }
    uint32_t pulse_width = esp_timer_get_time() - start;
    
    // Wait for bit to finish
    uint32_t end_wait = esp_timer_get_time();
    while (!bus_is_active()) {
        if ((esp_timer_get_time() - end_wait) > BIT_LENGTH * 2) break;
    }
    
    // Short pulse = bit 1, long pulse = bit 0
    return (pulse_width < READ_THRESHOLD_US) ? 1 : 0;
}

// ============================================================================
// MULTI-BIT OPERATIONS
// ============================================================================

// Send N bits from value, MSB first. Returns parity.
uint8_t IRAM_ATTR send_bits(uint16_t value, uint8_t nbits) {
    uint8_t parity = 0;
    for (int8_t i = nbits - 1; i >= 0; i--) {
        uint8_t bit = (value >> i) & 1;
        send_bit(bit);
        parity ^= bit;
    }
    return parity;
}

// Read N bits into value, MSB first. Returns parity.
uint8_t IRAM_ATTR read_bits(uint16_t *value, uint8_t nbits) {
    *value = 0;
    uint8_t parity = 0;
    for (uint8_t i = 0; i < nbits; i++) {
        int8_t bit = read_bit();
        if (bit < 0) return 0xFF; // error
        *value = (*value << 1) | bit;
        parity ^= bit;
    }
    return parity;
}

uint8_t IRAM_ATTR read_byte(uint8_t *byte) {
    uint16_t val = 0;
    uint8_t parity = read_bits(&val, 8);
    *byte = (uint8_t)val;
    return parity;
}

// ============================================================================
// FRAME OPERATIONS
// ============================================================================

// Wait for start bit, returns true if detected
bool IRAM_ATTR wait_for_start_bit() {
    // Wait for bus to become active
    uint32_t start = esp_timer_get_time();
    while (!bus_is_active()) {
        if ((esp_timer_get_time() - start) > 100000) return false; // 100ms timeout
    }
    
    // Measure pulse width
    start = esp_timer_get_time();
    while (bus_is_active()) {
        if ((esp_timer_get_time() - start) > 250) return false; // Too long
    }
    uint32_t width = esp_timer_get_time() - start;
    
    // Start bit should be ~169us
    return (width > 120 && width < 220);
}

// Read a complete frame from the bus
bool read_frame(avclan_frame_t *frame) {
    if (!wait_for_start_bit()) return false;
    
    portENTER_CRITICAL(&mux);
    
    uint16_t tmp;
    uint8_t parity, p_bit;
    
    // Broadcast bit
    read_bits(&tmp, 1);
    frame->broadcast = tmp;
    
    // Controller address (12 bits)
    parity = read_bits(&frame->controller_addr, 12);
    read_bits(&tmp, 1); // parity bit
    if (parity != (tmp & 1)) { portEXIT_CRITICAL(&mux); return false; }
    
    // Peripheral address (12 bits)
    parity = read_bits(&frame->peripheral_addr, 12);
    read_bits(&tmp, 1); // parity bit
    if (parity != (tmp & 1)) { portEXIT_CRITICAL(&mux); return false; }
    
    // ACK - send if addressed to us
    bool is_for_us = (!bus_muted) && 
                     (frame->peripheral_addr == ADDR_CD_CH1 ||
                      frame->peripheral_addr == ADDR_BROADCAST ||
                      frame->peripheral_addr == ADDR_GROUP1);
    
    if (frame->broadcast && is_for_us) {
        send_ack();
    } else {
        read_bits(&tmp, 1); // skip ack
    }
    
    // Control (4 bits)
    parity = read_bits(&tmp, 4);
    frame->control = tmp;
    read_bits(&tmp, 1); // parity
    if (frame->broadcast && is_for_us) send_ack();
    else read_bits(&tmp, 1);
    
    // Length (8 bits)
    parity = read_byte(&frame->length);
    read_bits(&tmp, 1); // parity
    if (frame->broadcast && is_for_us) send_ack();
    else read_bits(&tmp, 1);
    
    if (frame->length == 0 || frame->length > MAX_MSG_LEN) {
        portEXIT_CRITICAL(&mux);
        return false;
    }
    
    // Data bytes
    for (uint8_t i = 0; i < frame->length; i++) {
        parity = read_byte(&frame->data[i]);
        read_bits(&tmp, 1); // parity
        if (frame->broadcast && is_for_us) send_ack();
        else read_bits(&tmp, 1);
    }
    
    portEXIT_CRITICAL(&mux);
    return true;
}

// Send a complete frame on the bus
bool send_frame(const avclan_frame_t *frame) {
    if (bus_muted) return false;
    
    // Wait for bus to be idle
    uint32_t start = esp_timer_get_time();
    while (bus_is_active()) {
        if ((esp_timer_get_time() - start) > 5000) return false;
    }
    // Wait 2 bit lengths of idle
    delay_us_precise(BIT_LENGTH * 2);
    if (bus_is_active()) return false; // Someone else started
    
    portENTER_CRITICAL(&mux);
    
    uint8_t parity;
    
    send_start_bit();
    
    // Broadcast bit
    send_bit(frame->broadcast);
    
    // Controller address
    parity = send_bits(frame->controller_addr, 12);
    send_parity(parity);
    
    // Peripheral address
    parity = send_bits(frame->peripheral_addr, 12);
    send_parity(parity);
    
    // ACK (for unicast, read ack from receiver)
    if (frame->broadcast) {
        if (!read_ack()) {
            portEXIT_CRITICAL(&mux);
            Serial.println("NAK: Address");
            return false;
        }
    }
    
    // Control
    parity = send_bits(frame->control, 4);
    send_parity(parity);
    if (frame->broadcast && !read_ack()) {
        portEXIT_CRITICAL(&mux);
        Serial.println("NAK: Control");
        return false;
    }
    
    // Length
    parity = send_bits(frame->length, 8);
    send_parity(parity);
    if (frame->broadcast && !read_ack()) {
        portEXIT_CRITICAL(&mux);
        Serial.println("NAK: Length");
        return false;
    }
    
    // Data
    for (uint8_t i = 0; i < frame->length; i++) {
        parity = send_bits(frame->data[i], 8);
        send_parity(parity);
        if (frame->broadcast && !read_ack()) {
            portEXIT_CRITICAL(&mux);
            Serial.printf("NAK: Data[%d]\n", i);
            return false;
        }
    }
    
    portEXIT_CRITICAL(&mux);
    return true;
}

// ============================================================================
// CD CHANGER PROTOCOL HANDLERS
// ============================================================================

// Send PLUG announcement (broadcast to group 1FF)
void send_plug() {
    avclan_frame_t frame;
    frame.broadcast = 0; // broadcast
    frame.controller_addr = ADDR_CD_CH1;
    frame.peripheral_addr = ADDR_GROUP1;
    frame.control = 0x0F;
    frame.length = 4;
    frame.data[0] = DEV_COMM_CTRL;    // 0x01
    frame.data[1] = DEV_COMM_V1;      // 0x11
    frame.data[2] = 0x13;             // ?
    frame.data[3] = DEV_CD_CHANGER;   // 0x63
    
    if (send_frame(&frame)) {
        Serial.println(">> PLUG sent");
    } else {
        Serial.println("!! PLUG failed");
    }
}

// Send CD status broadcast
void send_cd_status() {
    avclan_frame_t frame;
    frame.broadcast = 0; // broadcast (multicast to group)
    frame.controller_addr = ADDR_CD_CH1;
    frame.peripheral_addr = ADDR_GROUP1;
    frame.control = 0x0F;
    frame.length = 11;
    frame.data[0]  = DEV_CD_CHANGER;   // 0x63
    frame.data[1]  = DEV_STATUS;        // 0x31
    frame.data[2]  = CMD_REPORT;        // 0xF1
    frame.data[3]  = 0x01;              // cd_loaded flags (cd1 loaded)
    frame.data[4]  = cd_status.state;
    frame.data[5]  = cd_status.disc;
    frame.data[6]  = cd_status.track;
    frame.data[7]  = cd_status.mins;
    frame.data[8]  = cd_status.secs;
    frame.data[9]  = cd_status.play_mode;
    frame.data[10] = cd_status.flags2;
    
    send_frame(&frame);
}

// Handle LAN check responses
void handle_lancheck(const avclan_frame_t *rx, uint8_t response_cmd) {
    avclan_frame_t tx;
    tx.broadcast = 1; // unicast
    tx.controller_addr = ADDR_CD_CH1;
    tx.peripheral_addr = ADDR_HEAD_UNIT_1;
    tx.control = 0x0F;
    tx.length = 4;
    tx.data[0] = 0x00;
    tx.data[1] = DEV_COMM_CTRL;
    tx.data[2] = 0x00;           // COMM v0
    tx.data[3] = response_cmd;
    
    delay_us_precise(200); // Small delay before responding
    
    if (send_frame(&tx)) {
        Serial.printf(">> LAN check response: 0x%02X\n", response_cmd);
    }
}

// Handle PING request
void handle_ping(const avclan_frame_t *rx) {
    avclan_frame_t tx;
    tx.broadcast = 1; // unicast
    tx.controller_addr = ADDR_CD_CH1;
    tx.peripheral_addr = ADDR_HEAD_UNIT_1;
    tx.control = 0x0F;
    tx.length = 5;
    tx.data[0] = 0x00;
    tx.data[1] = DEV_COMM_CTRL;
    tx.data[2] = 0x00;
    tx.data[3] = CMD_PING_RESP;      // 0x30
    tx.data[4] = rx->data[3];        // Echo sequence number
    tx.data[5] = 0x00;
    tx.length = 6;  // Corrected: ping response has 6 bytes
    
    delay_us_precise(200);
    
    if (send_frame(&tx)) {
        Serial.printf(">> PING response (seq: 0x%02X)\n", rx->data[3]);
    }
}

// Handle List Functions request
void handle_list_functions() {
    avclan_frame_t tx;
    tx.broadcast = 1; // unicast
    tx.controller_addr = ADDR_CD_CH1;
    tx.peripheral_addr = ADDR_HEAD_UNIT_1;
    tx.control = 0x0F;
    tx.length = 5;
    tx.data[0] = 0x00;
    tx.data[1] = DEV_COMM_CTRL;
    tx.data[2] = DEV_COMM_V1;
    tx.data[3] = CMD_LIST_FUNC_RESP;  // 0x10
    tx.data[4] = DEV_CD_CHANGER;      // 0x63
    
    delay_us_precise(200);
    
    if (send_frame(&tx)) {
        Serial.println(">> List Functions response");
    }
}

// Handle Enable/Disable function
void handle_function_change(uint8_t req_cmd) {
    uint8_t resp_cmd;
    
    if (req_cmd == CMD_ENABLE_FUNC_REQ) {
        resp_cmd = CMD_ENABLE_FUNC_RESP;
        enabled = true;
        is_playing = true;
        cd_status.state = CD_SEEKING;
        cd_status.flags2 = 0x80;
        cd_status.mins = 0x00;
        cd_status.secs = 0x00;
        Serial.println("** CD Changer ENABLED");
    } else {
        resp_cmd = CMD_DISABLE_FUNC_RESP;
        enabled = false;
        is_playing = false;
        cd_status.state = 0;
        cd_status.mins = 0x00;
        cd_status.secs = 0x00;
        Serial.println("** CD Changer DISABLED");
    }
    
    avclan_frame_t tx;
    tx.broadcast = 1; // unicast
    tx.controller_addr = ADDR_CD_CH1;
    tx.peripheral_addr = ADDR_HEAD_UNIT_1;
    tx.control = 0x0F;
    tx.length = 5;
    tx.data[0] = 0x00;
    tx.data[1] = DEV_CD_CHANGER;
    tx.data[2] = DEV_COMM_V1;
    tx.data[3] = resp_cmd;
    tx.data[4] = 0x01;
    
    delay_us_precise(200);
    send_frame(&tx);
    
    // After enable, send CD status
    if (enabled) {
        delay(50);
        send_cd_status();
    }
}

// Handle a report request from the head unit
void handle_report_request(uint8_t report_type) {
    uint8_t report_cmd;
    switch (report_type) {
        case CMD_REQUEST_REPORT:  report_cmd = CMD_REPORT;  break;
        case CMD_REQUEST_REPORT2: report_cmd = CMD_REPORT2; break;
        default: return;
    }
    
    avclan_frame_t tx;
    tx.broadcast = 0; // broadcast to group
    tx.controller_addr = ADDR_CD_CH1;
    tx.peripheral_addr = ADDR_GROUP1;
    tx.control = 0x0F;
    tx.length = 11;
    tx.data[0]  = DEV_CD_CHANGER;
    tx.data[1]  = DEV_STATUS;
    tx.data[2]  = report_cmd;
    tx.data[3]  = 0x01;              // cd1 loaded
    tx.data[4]  = cd_status.state;
    tx.data[5]  = cd_status.disc;
    tx.data[6]  = cd_status.track;
    tx.data[7]  = cd_status.mins;
    tx.data[8]  = cd_status.secs;
    tx.data[9]  = cd_status.play_mode;
    tx.data[10] = cd_status.flags2;
    
    delay_us_precise(200);
    send_frame(&tx);
    Serial.printf(">> Report 0x%02X sent\n", report_cmd);
}

// ============================================================================
// MAIN FRAME HANDLER
// ============================================================================

void handle_frame(const avclan_frame_t *frame) {
    // Print received frame for debugging
    Serial.printf("<< %s 0x%03X -> 0x%03X [%d]: ",
        frame->broadcast ? "UNI" : "BRO",
        frame->controller_addr,
        frame->peripheral_addr,
        frame->length);
    for (uint8_t i = 0; i < frame->length; i++) {
        Serial.printf("%02X ", frame->data[i]);
    }
    Serial.println();
    
    // === BROADCAST MESSAGES (addressed to FFF or 1FF) ===
    if (!frame->broadcast) {
        // Check for "any device in use" announcement from HU
        if (frame->controller_addr == ADDR_HEAD_UNIT_1 &&
            frame->length >= 3 &&
            frame->data[0] == DEV_COMM_V2 &&
            frame->data[1] == DEV_COMM_CTRL &&
            frame->data[2] == CMD_GENERAL_QUERY) {
            
            // HU is asking if anyone is there - respond with PLUG if not registered
            if (!registered) {
                delay(100); // Wait a bit before announcing
                send_plug();
                registered = true;
            }
        }
        
        // LAN diagnostic scan (broadcast)
        if (frame->controller_addr == ADDR_HEAD_UNIT_1 &&
            frame->data[0] == 0x00 &&
            frame->data[1] == DEV_COMM_CTRL) {
            
            switch (frame->data[2]) {
                case CMD_LANCHECK_SCAN_REQ:
                    handle_lancheck(frame, CMD_LANCHECK_SCAN_RESP);
                    break;
                case CMD_LANCHECK_REQ:
                    handle_lancheck(frame, CMD_LANCHECK_RESP);
                    break;
                case CMD_LANCHECK_END_REQ:
                    handle_lancheck(frame, CMD_LANCHECK_END_RESP);
                    break;
            }
        }
        
        // Advertise function (broadcast)
        if (frame->data[0] == DEV_COMM_V1 &&
            frame->data[1] == DEV_COMM_CTRL &&
            frame->data[2] == CMD_ADVERTISE_FUNC) {
            
            if (frame->data[3] == DEV_CD_CHANGER) {
                is_playing = true;
                cd_status.state = CD_PLAYBACK;
                Serial.println("** HU advertised CD Changer active");
            } else {
                is_playing = false;
                cd_status.state = 0;
            }
        }
        
        // Ping request (can be broadcast in LAN diag mode)
        if (frame->data[0] == DEV_COMM_V1 &&
            frame->data[1] == DEV_COMM_CTRL &&
            frame->data[2] == CMD_PING_REQ) {
            handle_ping(frame);
        }
        
        // List functions request (broadcast)
        if (frame->data[0] == DEV_COMM_V1 &&
            frame->data[1] == DEV_COMM_CTRL &&
            frame->data[2] == CMD_LIST_FUNC_REQ) {
            handle_list_functions();
        }
    }
    
    // === UNICAST MESSAGES (addressed to us) ===
    if (frame->broadcast && frame->peripheral_addr == ADDR_CD_CH1) {
        
        if (frame->data[0] == 0x00) {
            // Communication control messages
            if (frame->data[1] == DEV_COMM_V1 &&
                frame->data[2] == DEV_CD_CHANGER) {
                
                switch (frame->data[3]) {
                    case CMD_ENABLE_FUNC_REQ:
                        handle_function_change(CMD_ENABLE_FUNC_REQ);
                        break;
                    case CMD_DISABLE_FUNC_REQ:
                        handle_function_change(CMD_DISABLE_FUNC_REQ);
                        break;
                }
            }
            
            // Ping request (unicast in LAN diag mode)
            if (frame->data[1] == DEV_COMM_CTRL) {
                switch (frame->data[2]) {
                    case CMD_LANCHECK_SCAN_REQ:
                        handle_lancheck(frame, CMD_LANCHECK_SCAN_RESP);
                        break;
                    case CMD_LANCHECK_REQ:
                        handle_lancheck(frame, CMD_LANCHECK_RESP);
                        break;
                    case CMD_LANCHECK_END_REQ:
                        handle_lancheck(frame, CMD_LANCHECK_END_RESP);
                        break;
                    case CMD_PING_REQ:
                        handle_ping(frame);
                        break;
                }
            }
        }
        
        // Status/Report requests
        if (frame->data[0] == 0x00 &&
            (frame->data[1] == DEV_CMD_SW || frame->data[1] == DEV_STATUS) &&
            frame->data[2] == DEV_CD_CHANGER) {
            
            handle_report_request(frame->data[3]);
        }
    }
    
    // === PLUG ACK from HU ===
    if (frame->broadcast &&
        frame->controller_addr == ADDR_HEAD_UNIT_1 &&
        frame->peripheral_addr == ADDR_CD_CH1 &&
        frame->data[0] == 0x00 &&
        frame->data[1] == DEV_CMD_SW &&
        frame->data[2] == DEV_CD_CHANGER &&
        frame->data[3] == CMD_REQUEST_REPORT) {
        
        Serial.println("** PLUG acknowledged by HU!");
        registered = true;
        handle_report_request(CMD_REQUEST_REPORT);
    }
}

// ============================================================================
// BCD TIME COUNTER
// ============================================================================

uint8_t inc_bcd(uint8_t val) {
    if ((val & 0x0F) == 0x09) return val + 7;
    return val + 1;
}

void update_play_time() {
    if (!is_playing || !enabled) return;
    
    cd_status.secs = inc_bcd(cd_status.secs);
    if (cd_status.secs == 0x60) {
        cd_status.secs = 0x00;
        cd_status.mins = inc_bcd(cd_status.mins);
        if (cd_status.mins == 0xA0) {
            cd_status.mins = 0x00;
        }
    }
}

// ============================================================================
// SETUP & MAIN LOOP
// ============================================================================

void setup() {
    Serial.begin(115200);
    Serial.println("\n=== Toyota AVC-LAN CD Changer Emulator ===");
    Serial.println("Address: 0x360 (CD-CH1)");
    Serial.println("Target HU: 0x190");
    
    // Configure pins
    pinMode(AVC_PIN_RX, INPUT);
    pinMode(AVC_PIN_TX, OUTPUT);
    digitalWrite(AVC_PIN_TX, LOW); // Start with bus released
    
    pinMode(ACC_PIN, INPUT_PULLDOWN);
    pinMode(LED_PIN, OUTPUT);
    
    // Initialize CD status
    cd_status.cd_loaded = 0x01;  // CD1 loaded
    cd_status.state = CD_SEEKING_TRACK;
    cd_status.disc = 0x01;
    cd_status.track = 0x01;
    cd_status.mins = 0xFF;
    cd_status.secs = 0x7F;
    cd_status.play_mode = 0x00;
    cd_status.flags2 = 0xC0;
    
    // Wait for bus to stabilize
    delay(2000);
    Serial.println("Waiting for ACC...");
    
    // Optionally wait for ACC signal
    // while (!digitalRead(ACC_PIN)) { delay(100); }
    
    Serial.println("Starting AVC-LAN...");
    bus_muted = false;
    
    // Initial PLUG announcement
    delay(3000);  // Wait for HU to be ready
    send_plug();
    last_plug_time = millis();
}

void loop() {
    unsigned long now = millis();
    
    // Try to read frames from the bus
    avclan_frame_t frame;
    if (read_frame(&frame)) {
        handle_frame(&frame);
        digitalWrite(LED_PIN, !digitalRead(LED_PIN)); // Toggle LED on activity
    }
    
    // If not registered yet, keep sending PLUG every 5 seconds
    if (!registered && (now - last_plug_time > 5000)) {
        send_plug();
        last_plug_time = now;
    }
    
    // If playing, send periodic status updates (every ~2 seconds)
    if (enabled && is_playing && (now - last_status_time > 2000)) {
        // Update play time counter
        update_play_time();
        update_play_time(); // 2 seconds passed
        
        // Update state to playback if still seeking
        if (cd_status.state == CD_SEEKING || cd_status.state == CD_SEEKING_TRACK) {
            cd_status.state = CD_PLAYBACK;
            cd_status.mins = 0x00;
            cd_status.secs = 0x00;
            cd_status.flags2 = 0xC0;
        }
        
        send_cd_status();
        last_status_time = now;
    }
    
    // Handle serial commands for debugging
    if (Serial.available()) {
        char cmd = Serial.read();
        switch (cmd) {
            case 'p': // Send PLUG
                send_plug();
                break;
            case 's': // Send CD status
                send_cd_status();
                break;
            case 'e': // Toggle enabled
                enabled = !enabled;
                is_playing = enabled;
                Serial.printf("CD Changer %s\n", enabled ? "ENABLED" : "DISABLED");
                break;
            case 'r': // Reset
                registered = false;
                enabled = false;
                is_playing = false;
                Serial.println("RESET - will re-announce");
                break;
            case 'd': // Debug: print status
                Serial.printf("Registered: %d, Enabled: %d, Playing: %d\n",
                    registered, enabled, is_playing);
                Serial.printf("State: 0x%02X, Disc: %d, Track: %d, Time: %02X:%02X\n",
                    cd_status.state, cd_status.disc, cd_status.track,
                    cd_status.mins, cd_status.secs);
                break;
            case '?': // Help
                Serial.println("Commands: p=plug, s=status, e=enable, r=reset, d=debug, ?=help");
                break;
        }
    }
}
