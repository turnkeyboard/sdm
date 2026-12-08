///////////////////////////////////////////////////////////////////////////////
// \author (c)
//             2014 - 2026 Marco Paland (info@paland.design)
//             2015 - 2017 Bernhard Hempelmann (info@hempelmann.org)
//
// \license The MIT License (MIT)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
//
//
// \brief Single Wire Debug Monitor (SWDM): client, software UART and master in one header
// SWDM allows easy inspection and altering of memory / variable data of a running embedded system over a single wire / pin or any UART.
// SWDM uses a simple request/response protocol where the tester/PC is always the master generating the request
// and the device/board is the client (slave) sending the response.
// The respond must be received within 100 ms, if not the master marks it as "no answer".
// This one header serves both sides, the firmware and the master tool (sdm). C++11, no dependencies besides the
// standard headers <array>, <cstddef>, <cstdint> and <utility>: no heap, no I/O, no OS.
//
// swdm::client  The protocol of the device: bytes in, bytes out. Feed it the bytes of any UART, send what it
//               returns. It reads and writes the memory in the context of the caller.
// swdm::uart    The client on a single wire without any UART: a software UART.
//               NO UART! NO REQUIREMENTS! Just a pin and a 1 ms periodic tick. That's all.
// swdm::master  The protocol of the tester: encodes a request, checks the response (and the echo of a 1-wire line).
//               No I/O. The caller sends the request bytes, feeds every received byte into the master and
//               reports a timeout when the response does not arrive in time.
//
//
// Software UART (swdm::uart):
// It uses a service tick of 1ms, one bit is oversampled 4 times, which results in a baudrate of 250 bit/sec,
// every byte has a low start bit, a high stop bit and 8 data bits (LSB first). So a normal UART with 250 baud 8N1
// can be used on the PC master side for transmission / reception.
// The line is used in half duplex bidirectional mode. It is high for idle / recessive levels and low when
// active / dominant. After 40 samples (ms) of idle line the receiver starts again.
// Use a resistor pulled-up open collector pin on the board site or set the pin as input on a high level in your
// custom set_line() function.
//
//
// Protocol:
//
// request: | 0x55 | mode | address | data | crc |
//
// 0x55 (1 byte) :
// Request sync byte
//
// mode (1 byte) :
// bit 0-3 : data length, 0: 1 byte, 2: 3 bytes ... 15: 16 bytes
// bit 4-5 : addr length, 0: 2 byte, 1: 3 byte, 2: 4 byte, 3: 8 byte
// bit 6   : 0: byte access, 1: type access valid for uint8, uint16, uint32 and uint64 data length
// bit 7   : 0: read data command, 1: write data command
//
// address (2 - 8 bytes) :
// Big-endian order, MSB - the most significant address byte is sent first
//
// data (0 - 16 bytes) :
// On read command, no data byte is transmitted, data field is skipped
// Byte access: The byte of the specified address is send first, ascending address order byte by byte
// Type access: MSB first, valid are 1,2,4 and 8 data bytes, the most significant data byte is sent first
//
// crc (1 byte) :
// One byte CRC-8/MAXIM (Dallas 1-Wire): polynomial x^8 + x^5 + x^4 + 1, reflected (0x8C), init 0x00, LSB first,
// no final XOR (check value: 0xA1 over the ASCII bytes "123456789")
// CRC is build over mode, address and data bytes
//
//
// response: | 0xAA | data | crc |
//
// 0xAA (1 byte) :
// Response sync byte
//
// data (0 - 16 bytes)
// Requested data bytes of read command
// On write command no data is sent, the answer is | 0xAA | 0x00 |
// Byte access: The byte of the specified address is send first, ascending address order byte by byte
// Type access: MSB first, valid are 1, 2, 4 and 8 bytes, the most significant data byte is sent first
//
// crc (1 byte) :
// One byte CRC-8/MAXIM, as in the request
// CRC is built over data bytes, in case of a write command, crc is 0x00
//
// 1-wire mode of the master: TX and RX of the master UART share the line, so every request byte is received
// again (echo) before the response. The master checks the echo byte by byte, a mismatch means a bus collision or a
// wiring problem.
//
//
// Usage, device with the software UART:
//
//   #include "swdm.h"
//
//   class board_swdm final : public swdm::uart
//   {
//   protected:
//     // return the state of the swdm line / pin: true = high (idle/recessive), false = low (active/dominant)
//     virtual bool get_line() const { return gpio_read(SWDM_PIN); }
//
//     // set the swdm line / pin to value (true = high/idle, false = low)
//     // if you don't use an open collector driver, you MUST config the pin as input for high/idle levels
//     // and before setting the line to false/low it must be configured as an output.
//     virtual void set_line(bool value) const { gpio_write(SWDM_PIN, value); }
//   };
//
//   static board_swdm swdm_line;
//
//   void system_tick_1ms(void) {     // call the service routine with a rate of 1000 Hz
//     swdm_line.service();
//   }
//
// Usage, device with a UART (any baudrate, 8N1, separate RX and TX lines):
//
//   static swdm::client swdm_client;
//
//   void uart_received(std::uint8_t data) {   // every received byte, from the RX interrupt or a task
//     if (swdm_client.receive(data)) {         // a request was executed, send the response
//       std::uint8_t tx;
//       while (swdm_client.transmit(tx)) {
//         uart_send(tx);
//       }
//     }
//   }
//
// Usage, master:
//
//   swdm::master m(true);                          // 1-wire mode
//   swdm::request r;
//   r.address = 0x20001000U;
//   r.length  = 4U;
//   r.acc     = swdm::access::type;                // one uint32_t, MSB first
//   r.width   = swdm::min_addr_width(r.address, r.length);
//   uart_write(m.begin(r));                        // send the request bytes
//   timer_start(swdm::transaction_time_ms(r, 250U));   // bytes at 250 baud + SWDM_MAX_RESPONSE_TIME
//   while (m.state() == swdm::status::pending) {
//     if (uart_byte_received(&b)) m.feed(b);
//     else if (timer_expired())   m.timeout();
//   }
//   if (m.state() == swdm::status::ok) value = swdm::from_big_endian(m.data());
//
///////////////////////////////////////////////////////////////////////////////

#ifndef SWDM_H
#define SWDM_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>


// Defines the oversampling rate of the software UART
// The effective baud rate is the service_tick_rate / SWDM_SAMPLE_PERIOD
// For a service_tick_rate of 1 ms, the baud rate is 250 for 4 times oversampling
#define SWDM_SAMPLE_PERIOD      4U

// Defines the position where the bit is detected as a constant valid bit.
// Should be at 50 to 75% of the SAMPLE period, 0 is the first sample position
#define SWDM_SAMPLE_VALID_POS   2U

// Defines the number of consecutive high samples to detect a line idle condition
#define SWDM_SAMPLE_IDLE_COUNT  40U

// Defines the maximum response time in service ticks (normally 100 ticks = 100 ms)
#define SWDM_MAX_RESPONSE_TIME  100U

// Define this switch for 64 bit address support of the client. If undefined, up to 32 bit addresses are supported
// #define SWDM_64_BIT_ADDRESS_SUPPORT


namespace swdm {

///////////////////////////////////////////////////////////////////////////////
// P R O T O C O L

constexpr std::uint8_t request_sync      = 0x55U;   // first byte of a request
constexpr std::uint8_t response_sync     = 0xAAU;   // first byte of a response
constexpr std::size_t  max_data_length   = 16U;     // data bytes of a request / response
constexpr std::size_t  max_request_size  = 1U + 1U + 8U + max_data_length + 1U;   // sync + mode + 8 address bytes + 16 data bytes + crc
constexpr std::size_t  max_response_size = 1U + max_data_length + 1U;             // sync + 16 data bytes + crc


// Address width as encoded in mode bit 4-5
enum class addr_width : std::uint8_t {
  a16 = 0U,   // 2 bytes
  a24 = 1U,   // 3 bytes
  a32 = 2U,   // 4 bytes
  a64 = 3U    // 8 bytes
};


// Data access type as encoded in mode bit 6
enum class access : std::uint8_t {
  byte = 0U,  // memory order, any length 1..16
  type = 1U   // single 1/2/4/8 byte value, MSB first, read/written in one go by the client
};


// Result of a master transaction
enum class status : std::uint8_t {
  idle,           // no transaction started
  pending,        // waiting for more bytes
  ok,             // response complete and valid
  timeout,        // caller reported a timeout before the response was complete
  crc_error,      // response crc mismatch
  sync_error,     // first response byte is not 0xAA
  echo_error,     // 1-wire echo differs from the sent byte
  invalid_request // request parameters invalid (length, type access size, address width)
};


// One SWDM request of the master
struct request {
  bool          write   = false;
  access        acc     = access::byte;
  addr_width    width   = addr_width::a32;
  std::uint64_t address = 0U;
  std::uint8_t  length  = 1U;                         // 1..16 data bytes
  std::array<std::uint8_t, max_data_length> data = { { 0U } };  // write data, in wire order
};


/**
 * Read-only view of bytes
 * Made from a pointer and a length, a C array, or any contiguous container with data() and size():
 * std::array, std::vector, std::span ...
 */
class bytes
{
  const std::uint8_t* data_;
  std::size_t         size_;

public:
  constexpr bytes() noexcept
    : data_(nullptr)
    , size_(0U)
  { }

  constexpr bytes(const std::uint8_t* ptr, std::size_t length) noexcept
    : data_(ptr)
    , size_(length)
  { }

  template<std::size_t N>
  constexpr bytes(const std::uint8_t (&array)[N]) noexcept
    : data_(array)
    , size_(N)
  { }

  template<typename Container,
           typename = decltype(static_cast<const std::uint8_t*>(std::declval<const Container&>().data()) +
                               std::declval<const Container&>().size())>
  constexpr bytes(const Container& container) noexcept
    : data_(container.data())
    , size_(container.size())
  { }

  constexpr const std::uint8_t* data()  const noexcept { return data_; }
  constexpr std::size_t         size()  const noexcept { return size_; }
  constexpr bool                empty() const noexcept { return size_ == 0U; }
  constexpr const std::uint8_t* begin() const noexcept { return data_; }
  constexpr const std::uint8_t* end()   const noexcept { return data_ + size_; }
  constexpr std::uint8_t operator[](std::size_t index) const noexcept { return data_[index]; }
};


namespace detail {

// One CRC-8/MAXIM step, LSB first
inline std::uint8_t crc8_update(std::uint8_t crc, std::uint8_t data) noexcept
{
  for (std::uint_fast8_t i = 8U; i != 0U; --i) {
    const bool sum = ((crc ^ data) & 0x01U) != 0U;
    crc  = static_cast<std::uint8_t>(crc >> 1U);
    data = static_cast<std::uint8_t>(data >> 1U);
    if (sum) {
      crc = static_cast<std::uint8_t>(crc ^ 0x8CU);
    }
  }
  return crc;
}

} // namespace detail


/**
 * CRC-8/MAXIM (Dallas 1-Wire), reflected polynomial 0x8C, no final xor
 * Check value: crc8("123456789") == 0xA1
 * \param data Bytes to process
 * \param crc CRC of the bytes before (0 to start)
 */
inline std::uint8_t crc8(bytes data, std::uint8_t crc = 0U) noexcept
{
  for (std::size_t i = 0U; i < data.size(); ++i) {
    crc = detail::crc8_update(crc, data[i]);
  }
  return crc;
}


// Number of address bytes for the given width
inline std::size_t addr_bytes(addr_width width) noexcept
{
  switch (width) {
    case addr_width::a16 : return 2U;
    case addr_width::a24 : return 3U;
    case addr_width::a32 : return 4U;
    case addr_width::a64 : return 8U;
    default              : break;
  }
  return 4U;
}


///////////////////////////////////////////////////////////////////////////////
// C L I E N T

/**
 * SWDM client (device side): the protocol, bytes in and bytes out
 * No line, no UART, no OS: ISR-safe. Feed every received byte into receive(), when it returns true send the bytes
 * of transmit() until it returns false, then receive the next request.
 */
class client
{
  // noncopyable and not assignable
  client(const client&);
  const client& operator=(const client&);

  typedef enum tag_prot_state_type {
    rx_sync,
    rx_mode,
    rx_addr,
    rx_data,
    rx_crc,
    tx_sync,
    tx_data,
    tx_crc
  } prot_state_type;

  prot_state_type prot_state_;
  std::uint8_t    prot_mode_;
  std::uint8_t    prot_addr_[8];
  std::uint8_t    prot_data_[16];
  std::uint8_t    prot_crc_;
  std::uint8_t    prot_idx_;

public:
  // ctor
  client()
    : prot_state_(rx_sync)
    , prot_mode_(0U)
    , prot_crc_(0U)
    , prot_idx_(0U)
  { }


  /**
   * Process a received byte
   * \param data The received byte
   * \return True if a request with a correct CRC was executed: the response is ready, get all its bytes with
   *         transmit() before the next receive()
   */
  bool receive(std::uint8_t data)
  {
    switch (prot_state_) {
      case rx_sync :
        if (data == request_sync) {
          prot_state_ = rx_mode;
        }
        break;
      case rx_mode :
        prot_mode_  = data;
        prot_idx_   = 0U;
        prot_crc_   = 0U;
        prot_state_ = rx_addr;
        prot_crc_ = detail::crc8_update(prot_crc_, data);
        break;
      case rx_addr : {
        prot_addr_[prot_idx_++] = data;
        prot_crc_ = detail::crc8_update(prot_crc_, data);
        std::uint8_t width = (prot_mode_ & 0x30U) >> 4U;
        if ((width == 0U && prot_idx_ == 2U) ||   // 16 bit address
            (width == 1U && prot_idx_ == 3U) ||   // 24 bit address
            (width == 2U && prot_idx_ == 4U) ||   // 32 bit address
            (width == 3U && prot_idx_ == 8U)) {   // 64 bit address
          prot_idx_   = 0U;
          prot_state_ = prot_mode_ & 0x80U ? rx_data : rx_crc;
        }
        break;
      }
      case rx_data :
        prot_data_[prot_idx_++] = data;
        prot_crc_ = detail::crc8_update(prot_crc_, data);
        if (prot_idx_ > (prot_mode_ & 0x0FU)) {
          prot_state_ = rx_crc;
        }
        break;
      case rx_crc :
        if (data == prot_crc_) {
          // CRC correct - execute request, the response is ready
          execute();
          prot_state_ = tx_sync;
          return true;
        }
        // CRC error - discard command, wait for next rx sync byte
        prot_state_ = rx_sync;
        break;
      default :
        prot_state_ = rx_sync;
        break;
    }
    return false;
  }


  /**
   * Get the next byte of the response
   * \param data The byte to send
   * \return True if data is valid, false if there is nothing (more) to send
   */
  bool transmit(std::uint8_t& data)
  {
    switch (prot_state_) {
      case tx_sync :
        prot_idx_   = 0U;
        prot_crc_   = 0U;
        prot_state_ = prot_mode_ & 0x80U ? tx_crc : tx_data;  // skip data on write command
        data = response_sync;
        return true;
      case tx_data :
        data = prot_data_[prot_idx_];
        prot_crc_ = detail::crc8_update(prot_crc_, data);
        if (++prot_idx_ >= ((prot_mode_ & 0x0FU) + 1U)) {
          prot_state_ = tx_crc;
        }
        return true;
      case tx_crc :
        data = prot_crc_;
        prot_state_ = rx_sync;
        return true;
      default :
        // receiving: nothing to send
        return false;
    }
  }


  /**
   * Discard a partial request (framing error of the UART), wait for the next rx sync byte
   */
  void reset()
  {
    prot_state_ = rx_sync;
  }


private:
  /**
   * Process and execute the received request
   */
  void execute()
  {
    // get address width
    std::uint_fast8_t addr_length = (prot_mode_ & 0x30U) >> 4U;
    switch (addr_length) {
      case 0U : addr_length = 2U; break;   // 16 bit address
      case 1U : addr_length = 3U; break;   // 24 bit address
      case 2U : addr_length = 4U; break;   // 32 bit address
      case 3U : addr_length = 8U; break;   // 64 bit address
      default : break;
    }

    // assemble address
  #if defined(SWDM_64_BIT_ADDRESS_SUPPORT)
    std::uint64_t addr = 0UL;
  #else
    std::uint32_t addr = 0UL;
  #endif

    for (std::uint_fast8_t i = std::uint_fast8_t(0U); i < addr_length; ++i) {
      addr <<= 8U;
      addr |= prot_addr_[i];
    }

    // data length
    const std::uint_fast8_t data_length = (prot_mode_ & 0x0FU) + std::uint_fast8_t(1U);

    if (prot_mode_ & 0x80U) {
      // write command
      if (prot_mode_ & 0x40U) {
        // write type access
        switch (data_length) {
          case 1U : {
            *reinterpret_cast<volatile std::uint8_t*>(addr) = prot_data_[0];
            break;
          }
          case 2U : {
            const std::uint16_t value = static_cast<std::uint16_t>(
              (static_cast<std::uint16_t>(prot_data_[0]) << 8U) |
              (static_cast<std::uint16_t>(prot_data_[1])));
            *reinterpret_cast<volatile std::uint16_t*>(addr) = value;
            break;
          }
          case 4U : {
            const std::uint32_t value =
              (static_cast<std::uint32_t>(prot_data_[0]) << 24U) |
              (static_cast<std::uint32_t>(prot_data_[1]) << 16U) |
              (static_cast<std::uint32_t>(prot_data_[2]) <<  8U) |
              (static_cast<std::uint32_t>(prot_data_[3]));
            *reinterpret_cast<volatile std::uint32_t*>(addr) = value;
            break;
          }
          case 8U : {
            const std::uint64_t value =
              (static_cast<std::uint64_t>(prot_data_[0]) << 56U) |
              (static_cast<std::uint64_t>(prot_data_[1]) << 48U) |
              (static_cast<std::uint64_t>(prot_data_[2]) << 40U) |
              (static_cast<std::uint64_t>(prot_data_[3]) << 32U) |
              (static_cast<std::uint64_t>(prot_data_[4]) << 24U) |
              (static_cast<std::uint64_t>(prot_data_[5]) << 16U) |
              (static_cast<std::uint64_t>(prot_data_[6]) <<  8U) |
              (static_cast<std::uint64_t>(prot_data_[7]));
            *reinterpret_cast<volatile std::uint64_t*>(addr) = value;
            break;
          }
          default :
            // invalid data type, use byte access
            for (std::uint_fast8_t i = 0U; i < data_length; i++) {
              *reinterpret_cast<volatile std::uint8_t*>(addr++) = prot_data_[i];
            }
            break;
        }
      }
      else {
        // write byte access
        for (std::uint_fast8_t i = 0U; i < data_length; i++) {
          *reinterpret_cast<volatile std::uint8_t*>(addr++) = prot_data_[i];
        }
      }
    }
    else {
      // read command
      if (prot_mode_ & 0x40U) {
        // read type access
        switch (data_length) {
          case 1U : {
            prot_data_[0] = *reinterpret_cast<volatile std::uint8_t*>(addr);
            break;
          }
          case 2U : {
            std::uint16_t value = *reinterpret_cast<volatile std::uint16_t*>(addr);
            for (std::int_fast8_t tries = 4U; --tries && (value != *reinterpret_cast<volatile std::uint16_t*>(addr)); value = *reinterpret_cast<volatile std::uint16_t*>(addr));
            prot_data_[0] = byte_part<std::uint16_t, 1U>(value);     // MSB
            prot_data_[1] = byte_part<std::uint16_t, 0U>(value);     // LSB
            break;
          }
          case 4U : {
            std::uint32_t value = *reinterpret_cast<volatile std::uint32_t*>(addr);
            for (std::int_fast8_t tries = 4U; --tries && (value != *reinterpret_cast<volatile std::uint32_t*>(addr)); value = *reinterpret_cast<volatile std::uint32_t*>(addr));
            prot_data_[0] = byte_part<std::uint32_t, 3U>(value);     // MSB
            prot_data_[1] = byte_part<std::uint32_t, 2U>(value);
            prot_data_[2] = byte_part<std::uint32_t, 1U>(value);
            prot_data_[3] = byte_part<std::uint32_t, 0U>(value);     // LSB
            break;
          }
          case 8U : {
            std::uint64_t value = *reinterpret_cast<volatile std::uint64_t*>(addr);
            for (std::int_fast8_t tries = 4U; --tries && (value != *reinterpret_cast<volatile std::uint64_t*>(addr)); value = *reinterpret_cast<volatile std::uint64_t*>(addr));
            prot_data_[0] = byte_part<std::uint64_t, 7U>(value);     // MSB
            prot_data_[1] = byte_part<std::uint64_t, 6U>(value);
            prot_data_[2] = byte_part<std::uint64_t, 5U>(value);
            prot_data_[3] = byte_part<std::uint64_t, 4U>(value);
            prot_data_[4] = byte_part<std::uint64_t, 3U>(value);
            prot_data_[5] = byte_part<std::uint64_t, 2U>(value);
            prot_data_[6] = byte_part<std::uint64_t, 1U>(value);
            prot_data_[7] = byte_part<std::uint64_t, 0U>(value);     // LSB
            break;
          }
          default :
            // invalid data type, use byte access
            for (std::uint_fast8_t i = 0U; i < data_length; i++) {
              prot_data_[i] = *reinterpret_cast<volatile std::uint8_t*>(addr++);
            }
            break;
        }
      }
      else {
        // read byte access
        for (std::uint_fast8_t i = 0U; i < data_length; i++) {
          prot_data_[i] = *reinterpret_cast<volatile std::uint8_t*>(addr++);
        }
      }
    }
  }


  ////////////////////////////////////////////////////////////////////////
  // H E L P E R   F U N C T I O N S

  /**
   * Return the according byte of the given position
   * \param Long Type of the value
   * \param Position Byte position to return, 0 is LSB
   * \param value The Long value
   * \return The byte of the Long value at the given position
   */
  template<typename LongType, const std::uint_fast8_t Position>
  inline std::uint8_t byte_part(const LongType& value) const
  {
    return static_cast<std::uint8_t>(value >> (Position * 8U));
  }
};


///////////////////////////////////////////////////////////////////////////////
// S O F T W A R E   U A R T

/**
 * SWDM client on a single wire: a software UART (4 times oversampled, half duplex) feeds the client
 * Derive from it, implement get_line() and set_line() and call service() every 1 ms.
 */
class uart : public client
{
  // noncopyable and not assignable
  uart(const uart&);
  const uart& operator=(const uart&);

  typedef enum tag_state_type {
    rx_start_bit,
    rx_data_bits,
    rx_stop_bit,
    tx_start_bit,
    tx_data_bits,
    tx_stop_bit
  } state_type;

  state_type      uart_state_;
  std::uint8_t    uart_buffer_;
  std::uint8_t    uart_data_bit_count_;

  bool            bit_detect_last_state_;
  std::uint8_t    bit_detect_sample_count_;
  std::uint8_t    bit_detect_idle_count_;

public:
  // ctor
  uart()
    : uart_state_(rx_start_bit)
    , uart_buffer_(0U)
    , uart_data_bit_count_(0U)
    , bit_detect_last_state_(true)
    , bit_detect_sample_count_(0U)
    , bit_detect_idle_count_(0U)
  { }


  /**
   * Service routine, MUST be called periodically with 1000 Hz (1 ms)
   */
  void service()
  {
    if (uart_state_ == tx_data_bits || uart_state_ == tx_start_bit || uart_state_ == tx_stop_bit) {
      // transmission
      if (bit_detect_sample_count_ == 0U) {
        // bit period done
        uart_bit(true);
      }
    }
    else {
      // reception
      const bool line = get_line();

      // sync is done on every level change
      if (line != bit_detect_last_state_) {
        // line level has changed, new bit cell started
        bit_detect_last_state_   = line;
        bit_detect_sample_count_ = 0U;
      }
      else {
        // no level change
        if ((bit_detect_sample_count_ == SWDM_SAMPLE_VALID_POS) &&
            (bit_detect_idle_count_   <  SWDM_SAMPLE_IDLE_COUNT)) {
          // valid bit detected
          uart_bit(line);
        }
        // idle detection
        bit_detect_idle_count_ = line ? bit_detect_idle_count_ + 1U : 0U;
        if (bit_detect_idle_count_ >= SWDM_SAMPLE_IDLE_COUNT) {
          // line is idle, reset uart
          bit_detect_idle_count_ = SWDM_SAMPLE_IDLE_COUNT;
          uart_state_ = rx_start_bit;
        }
      }
    }
    if (++bit_detect_sample_count_ == SWDM_SAMPLE_PERIOD) {
      bit_detect_sample_count_ = 0U;
    }
  }


protected:
  /**
   * Line (pin) access function to get the actual line / pin state
   * This function MUST be defined in your derived class
   * \return The actual state of the swdm line / pin: true = high (idle/recessive), false = low (active/dominant)
   */
  virtual bool get_line(void) const = 0;


  /**
   * Line (pin) access function to set the actual line / pin state
   * This function MUST be defined in your derived class
   * \param value The new state of the swdm line / pin: true = high (idle/recessive), false = low (active/dominant)
   */
  virtual void set_line(bool value) const = 0;


private:
  /**
   * Software UART, called by the service routine, when a valid bit is received or when a bit should be transmitted
   * \param bit The value of the received bit
   */
  void uart_bit(bool bit)
  {
    switch (uart_state_) {
      case rx_start_bit :
        if (!bit) {
          // start bit detected
          uart_data_bit_count_ = 0U;
          uart_state_ = rx_data_bits;
          break;
        }
        break;
      case rx_data_bits :
        // LSB is transmitted first
        uart_buffer_ = static_cast<std::uint8_t>(uart_buffer_ >> 1U) | (bit ? 0x80U : 0x00U);
        if (++uart_data_bit_count_ >= 8U) {
          uart_state_ = rx_stop_bit;
        }
        break;
      case rx_stop_bit :
        uart_state_ = rx_start_bit;
        if (bit) {
          // valid byte received, if no stop bit is detected, it's a framing error, discard data
          if (receive(uart_buffer_)) {
            // request executed, start the transmission of the response
            send_next();
          }
        }
        else {
          // framing error, discard data
          reset();                      // reset the protocol state, because a byte error decays the whole command
        }
        break;
      case tx_start_bit :
        // send start bit
        set_line(false);
        uart_data_bit_count_ = 0U;
        uart_state_ = tx_data_bits;
        break;
      case tx_data_bits :
        // send data bits, LSB is first
        set_line(uart_buffer_ & 0x01U);
        uart_buffer_ >>= 1U;
        if (++uart_data_bit_count_ >= 8U) {
          uart_state_ = tx_stop_bit;
        }
        break;
      case tx_stop_bit :
        // send stop bit
        set_line(true);
        uart_state_ = rx_start_bit;
        // byte transmission complete, send the next byte of the response (transmitter empty)
        send_next();
        break;
      default :
        break;
    }
  }


  /**
   * Start the transmission of the next response byte, if there is one
   */
  void send_next()
  {
    std::uint8_t data = 0U;
    if (transmit(data)) {
      uart_buffer_ = data;
      uart_state_  = tx_start_bit;
    }
  }
};


///////////////////////////////////////////////////////////////////////////////
// M A S T E R

// Smallest address width that can address [address, address + length - 1]
inline addr_width min_addr_width(std::uint64_t address, std::size_t length) noexcept
{
  // the client increments the address for byte access, the last byte must be addressable as well
  const std::uint64_t last = address + (length ? length - 1U : 0U);
  if (last < address) {
    return addr_width::a64;   // wrap around
  }
  if (last <= 0xFFFFULL) {
    return addr_width::a16;
  }
  if (last <= 0xFFFFFFULL) {
    return addr_width::a24;
  }
  if (last <= 0xFFFFFFFFULL) {
    return addr_width::a32;
  }
  return addr_width::a64;
}


// True if the request parameters are valid
inline bool is_valid(const request& r) noexcept
{
  const std::size_t length = r.length;
  if ((length < 1U) || (length > max_data_length)) {
    return false;
  }
  if ((r.acc == access::type) && ((length > 8U) || ((length & (length - 1U)) != 0U))) {
    return false;   // type access is 1, 2, 4 or 8 bytes
  }
  if (static_cast<unsigned>(r.width) > static_cast<unsigned>(addr_width::a64)) {
    return false;   // not encodable in mode bit 4-5
  }
  const std::size_t ab = addr_bytes(r.width);
  return (ab == 8U) || ((r.address >> (ab * 8U)) == 0U);   // address must fit into the width
}


// Request size on the wire in bytes (0 if invalid)
inline std::size_t request_size(const request& r) noexcept
{
  return is_valid(r) ? (1U + 1U + addr_bytes(r.width) + (r.write ? static_cast<std::size_t>(r.length) : 0U) + 1U) : 0U;
}


// Expected response size on the wire in bytes
inline std::size_t response_size(const request& r) noexcept
{
  return 1U + (r.write ? 0U : static_cast<std::size_t>(r.length)) + 1U;
}


/**
 * Encode the request
 * \param r The request
 * \param out Buffer of max_request_size bytes
 * \return The number of bytes written to out, 0 if the request is invalid
 */
inline std::size_t encode(const request& r, std::uint8_t* out) noexcept
{
  if (!is_valid(r) || (out == nullptr)) {
    return 0U;
  }
  std::size_t n = 0U;
  out[n++] = request_sync;
  out[n++] = static_cast<std::uint8_t>(
    ((r.length - 1U) & 0x0FU) |
    (static_cast<unsigned>(r.width) << 4U) |
    ((r.acc == access::type) ? 0x40U : 0x00U) |
    (r.write ? 0x80U : 0x00U));

  const std::size_t ab = addr_bytes(r.width);
  for (std::size_t i = ab; i != 0U; --i) {
    out[n++] = static_cast<std::uint8_t>(r.address >> ((i - 1U) * 8U));   // MSB first
  }
  if (r.write) {
    for (std::size_t i = 0U; i < static_cast<std::size_t>(r.length); ++i) {
      out[n++] = r.data[i];
    }
  }
  out[n] = crc8(bytes(out + 1U, n - 1U));   // over mode, address and data (without sync)
  return n + 1U;
}


/**
 * Encode the request into a container (std::array, std::span ...)
 * \return The number of bytes written to out, 0 if the request is invalid or out is smaller than max_request_size
 */
template<typename Container,
         typename = decltype(static_cast<std::uint8_t*>(std::declval<Container&>().data()) + std::declval<Container&>().size())>
inline std::size_t encode(const request& r, Container&& out) noexcept
{
  return (out.size() >= max_request_size) ? encode(r, out.data()) : 0U;
}


/**
 * Worst case duration of a complete transaction in ms, the time of the master's response timer:
 * request + (echo, which overlaps the request) + response, each byte 10 bit times at the given baud rate,
 * plus the response time of the client (SWDM_MAX_RESPONSE_TIME, service ticks of 1 ms)
 * plus margin_ms (latency of the caller's transport, e.g. a USB serial adapter).
 */
inline std::uint32_t transaction_time_ms(const request& r, std::uint32_t baud, std::uint32_t margin_ms = 0U) noexcept
{
  if (baud == 0U) {
    return SWDM_MAX_RESPONSE_TIME + margin_ms;
  }
  const std::uint64_t n = request_size(r) + response_size(r);
  // 10 bit per byte (start + 8 data + stop), round up
  return static_cast<std::uint32_t>((n * 10U * 1000U + baud - 1U) / baud) + SWDM_MAX_RESPONSE_TIME + margin_ms;
}


// Big-endian (wire order of type access) bytes -> value
inline std::uint64_t from_big_endian(bytes data) noexcept
{
  std::uint64_t value = 0U;
  for (std::size_t i = 0U; i < data.size(); ++i) {
    value = (value << 8U) | data[i];
  }
  return value;
}


// Value -> big-endian bytes (type access), length 1..8
inline void to_big_endian(std::uint64_t value, std::uint8_t* out, std::size_t length) noexcept
{
  for (std::size_t i = length; i != 0U; --i) {
    out[i - 1U] = static_cast<std::uint8_t>(value);
    value >>= 8U;
  }
}


// Value -> big-endian bytes (type access) into a container (std::array, std::span ...) of 1..8 bytes
template<typename Container,
         typename = decltype(static_cast<std::uint8_t*>(std::declval<Container&>().data()) + std::declval<Container&>().size())>
inline void to_big_endian(std::uint64_t value, Container&& out) noexcept
{
  to_big_endian(value, out.data(), out.size());
}


// Value -> big-endian bytes (type access) into a C array of 1..8 bytes
template<std::size_t N>
inline void to_big_endian(std::uint64_t value, std::uint8_t (&out)[N]) noexcept
{
  to_big_endian(value, out, N);
}


/**
 * SWDM master transaction engine
 * Usage:
 *   auto tx = m.begin(req);           // send tx bytes, start a timer of transaction_time_ms(req, baud)
 *   for each received byte: st = m.feed(b); if (st != status::pending) done
 *   when the timer expires: m.timeout()
 */
class master
{
public:
  constexpr explicit master(bool echo_mode = false) noexcept
    : echo_(echo_mode)
    , req_()
    , state_(status::idle)
    , phase_(phase::sync)
    , tx_()
    , tx_len_(0U)
    , echo_idx_(0U)
    , rx_data_()
    , rx_len_(0U)
    , rx_crc_(0U)
    , calc_crc_(0U)
  { }

  // 1-wire (echo) mode, takes effect with the next begin()
  void set_echo(bool echo_mode) noexcept { echo_ = echo_mode; }
  bool echo() const noexcept { return echo_; }

  /**
   * Start a new transaction, any pending one is dropped
   * \return The bytes to transmit, empty if the request is invalid (state() is invalid_request then)
   */
  bytes begin(const request& r) noexcept
  {
    reset();
    req_    = r;
    tx_len_ = encode(r, tx_);
    if (tx_len_ == 0U) {
      state_ = status::invalid_request;
      return bytes();
    }
    phase_ = echo_ ? phase::echo : phase::sync;
    state_ = status::pending;
    return bytes(tx_, tx_len_);
  }

  // Feed one received byte, returns the new state
  status feed(std::uint8_t rx) noexcept
  {
    if (state_ != status::pending) {
      return state_;   // stray byte outside of a transaction, ignored
    }
    switch (phase_) {
      case phase::echo :
        if (rx != tx_[echo_idx_]) {
          state_ = status::echo_error;
          break;
        }
        if (++echo_idx_ == tx_len_) {
          phase_ = phase::sync;
        }
        break;

      case phase::sync :
        if (rx != response_sync) {
          state_ = status::sync_error;
          break;
        }
        phase_ = req_.write ? phase::crc : phase::data;
        break;

      case phase::data :
        rx_data_[rx_len_++] = rx;
        calc_crc_ = detail::crc8_update(calc_crc_, rx);
        if (rx_len_ == static_cast<std::size_t>(req_.length)) {
          phase_ = phase::crc;
        }
        break;

      case phase::crc :
        rx_crc_ = rx;
        state_  = (rx == calc_crc_) ? status::ok : status::crc_error;
        break;

      default :
        break;
    }
    return state_;
  }

  // Feed several received bytes, stops at the end of the transaction.
  // \return the new state, consumed is set to the number of bytes used
  status feed(bytes rx, std::size_t* consumed = nullptr) noexcept
  {
    std::size_t n = 0U;
    for (; (n < rx.size()) && (state_ == status::pending); ++n) {
      (void)feed(rx[n]);
    }
    if (consumed != nullptr) {
      *consumed = n;
    }
    return state_;
  }

  // The caller's response timer (transaction_time_ms) expired
  status timeout() noexcept
  {
    if (state_ == status::pending) {
      state_ = status::timeout;
    }
    return state_;
  }

  // Abort the transaction (e.g. port closed), keeps the echo mode
  void reset() noexcept
  {
    req_      = request();
    state_    = status::idle;
    phase_    = phase::sync;
    tx_len_   = 0U;
    echo_idx_ = 0U;
    rx_len_   = 0U;
    rx_crc_   = 0U;
    calc_crc_ = 0U;
  }

  status state() const noexcept { return state_; }
  const request& current() const noexcept { return req_; }

  // Response data (read command), valid when state() == ok
  bytes data() const noexcept { return bytes(rx_data_, rx_len_); }

  // Received response crc and calculated crc (diagnostics)
  std::uint8_t rx_crc() const noexcept { return rx_crc_; }
  std::uint8_t calc_crc() const noexcept { return calc_crc_; }

private:
  enum class phase : std::uint8_t { echo, sync, data, crc };   // valid while state_ == pending

  bool          echo_;
  request       req_;
  status        state_;
  phase         phase_;

  std::uint8_t  tx_[max_request_size];
  std::size_t   tx_len_;
  std::size_t   echo_idx_;

  std::uint8_t  rx_data_[max_data_length];
  std::size_t   rx_len_;
  std::uint8_t  rx_crc_;
  std::uint8_t  calc_crc_;
};

} // namespace swdm

#endif // SWDM_H
