| Supported Targets | ESP32 | ESP32-C2 | ESP32-C3 | ESP32-C5 | ESP32-C6 | ESP32-C61 | ESP32-H2 | ESP32-H21 | ESP32-H4 | ESP32-P4 | ESP32-S2 | ESP32-S3 | Linux |
| ----------------- | ----- | -------- | -------- | -------- | -------- | --------- | -------- | --------- | -------- | -------- | -------- | -------- | ----- |

# ESP32 Magic Card Randomizer

An ESP32 application that retrieves and displays random Magic: The Gathering cards from the [Scryfall API](https://scryfall.com/docs/api). Press a button to get a random card with its details displayed on the serial monitor.

## Features

- **WiFi Connectivity** - Connects to your WiFi network
- **HTTP Client** - Makes API requests to Scryfall
- **JSON Parsing** - Parses card data from the API response
- **Button Interface** - Press the BOOT button (GPIO0) to fetch a random card
- **Serial Output** - Displays card information on the serial monitor

## Prerequisites

### ESP-IDF Setup
This project requires ESP-IDF v6.0 or later. The ESP-IDF framework should be located at:
```
~/Documents/work/esp/esp-idf-framework
```

If you haven't set up ESP-IDF yet, follow the [ESP-IDF Getting Started Guide](https://docs.espressif.com/projects/esp-idf/en/stable/get-started/index.html).

### Shell Configuration
ESP-IDF environment is automatically loaded when you open a new shell. If you need to set it up manually:

```bash
export IDF_PATH="$HOME/Documents/work/esp/esp-idf-framework"
source "$IDF_PATH/export.sh"
```

### WiFi Configuration
Before building, you need to configure your WiFi credentials. The project uses a separate configuration file to keep credentials secure:

1. **Copy the template file:**
   ```bash
   cp main/wifi_config.h.template main/wifi_config.h
   ```

2. **Edit the configuration file:**
   ```bash
   nano main/wifi_config.h
   ```

3. **Update with your credentials:**
   ```c
   #define WIFI_SSID      "YOUR_WIFI_SSID"
   #define WIFI_PASS      "YOUR_WIFI_PASSWORD"
   ```

**Security Note:** The `wifi_config.h` file is automatically ignored by git to prevent accidentally committing your credentials to version control.

## Quick Start

### 1. Configure WiFi
Copy the template and update with your WiFi credentials:
```bash
cp main/wifi_config.h.template main/wifi_config.h
# Edit main/wifi_config.h with your actual WiFi credentials
```

### 2. Build the Project
```bash
# Set target chip (ESP32, ESP32-S2, ESP32-C3, etc.)
idf.py set-target esp32

# Build the project
idf.py build
```

### 3. Flash to Device
```bash
# Flash the application to your ESP32
idf.py flash
```

### 4. Monitor Output
```bash
# Monitor the serial output
idf.py flash monitor
```

**To stop the monitor:** Press `Ctrl+C`

## How to Use

1. **Connect your ESP32** to your computer via USB
2. **Flash the application** using the instructions above
3. **Open the serial monitor** to see the output
4. **Press the BOOT button** (GPIO0) on your ESP32 development board
5. **Watch the output** - you'll see a random Magic card displayed!

## Example Output

When you press the button, you'll see output like this:

```
I (1234) MAGIC_CARD: Button pressed! Fetching random card...
I (2345) MAGIC_CARD: HTTP Client Connected
I (3456) MAGIC_CARD: HTTP Status = 200, content_length = 1234

=== RANDOM MAGIC CARD ===
Name: Lightning Bolt
Mana Cost: {R}
Type: Instant
Oracle Text:
Lightning Bolt deals 3 damage to any target.
Image URL: https://c1.scryfall.com/file/scryfall-cards/normal/front/0/0/00030770-5b15-4d4c-a3a4-8b4e3a3d5b1a.jpg
========================
```

## API Usage

This project uses the [Scryfall API](https://scryfall.com/docs/api) to fetch random Magic cards. The application:

- Makes HTTP GET requests to `https://api.scryfall.com/cards/random`
- Includes proper headers as required by the API
- Parses the JSON response to extract card information
- Displays the card details on the serial monitor

### Rate Limiting
The Scryfall API has rate limits. This application includes a 50-100ms delay between requests to be respectful to the API.

## Detailed Instructions

### Building the Project

1. **Set the target chip:**
   ```bash
   idf.py set-target esp32
   ```
   Replace `esp32` with your target chip (esp32-s2, esp32-c3, etc.)

2. **Build the project:**
   ```bash
   idf.py build
   ```
   This will create the binary files in the `build/` directory.

### Flashing to ESP32

1. **Connect your ESP32** to your computer via USB
2. **Flash the application:**
   ```bash
   idf.py flash
   ```
   The tool will automatically detect the correct port.

3. **If you need to specify a port:**
   ```bash
   idf.py -p /dev/cu.usbserial-XXXXX flash
   ```

### Monitoring Output

1. **Flash and monitor in one command:**
   ```bash
   idf.py flash monitor
   ```

2. **Or monitor an already flashed device:**
   ```bash
   idf.py monitor
   ```

3. **To stop monitoring:** Press `Ctrl+C`

## Project Structure

```
├── CMakeLists.txt              # Main project CMake configuration
├── main/
│   ├── CMakeLists.txt          # Main component CMake configuration
│   └── hello_world_main.c      # Main application source code
├── build/                      # Build output directory
│   ├── HelloWorld.bin          # Application binary
│   ├── HelloWorld.elf          # ELF file with debug symbols
│   └── bootloader/             # Bootloader files
└── README.md                   # This file
```

## Configuration

### Menu Configuration
To configure project settings:
```bash
idf.py menuconfig
```

### Common Configurations
- **Serial Monitor Baud Rate:** Default is 115200
- **Flash Size:** Configure based on your ESP32 model
- **Partition Table:** Default factory partition table
- **WiFi Settings:** Configure in the source code

## Troubleshooting

### Common Issues

1. **"idf.py command not found"**
   - Ensure ESP-IDF environment is loaded: `source ~/.bash_profile`
   - Check that `IDF_PATH` is set correctly

2. **WiFi connection fails**
   - Check your WiFi credentials in the source code
   - Ensure your WiFi network is 2.4GHz (ESP32 doesn't support 5GHz)
   - Check signal strength and distance from router

3. **HTTP request fails**
   - Check internet connectivity
   - Verify the Scryfall API is accessible
   - Check firewall settings

4. **Button not responding**
   - Ensure you're pressing the correct button (BOOT button on most dev boards)
   - Check GPIO configuration in the code
   - Try pressing and holding the button

5. **Flash failure**
   - Check USB connection
   - Try a different USB cable
   - Press and hold the BOOT button while flashing
   - Lower baud rate in `menuconfig`

6. **Port not found**
   - Check device manager (Windows) or `ls /dev/cu.*` (macOS/Linux)
   - Install USB-to-UART drivers if needed

7. **Build errors**
   - Clean build: `idf.py fullclean`
   - Rebuild: `idf.py build`

### Getting Help

- **Hardware connection issues:** Run `idf.py -p PORT monitor` and reboot your board
- **Baud rate issues:** Lower the baud rate in `menuconfig`
- **ESP32.com forum:** [https://esp32.com/](https://esp32.com/)
- **GitHub issues:** [https://github.com/espressif/esp-idf/issues](https://github.com/espressif/esp-idf/issues)
- **Scryfall API docs:** [https://scryfall.com/docs/api](https://scryfall.com/docs/api)

## Development Workflow

### Typical Development Cycle
1. **Edit code** in `main/hello_world_main.c`
2. **Build:** `idf.py build`
3. **Flash:** `idf.py flash`
4. **Monitor:** `idf.py monitor`
5. **Test:** Press the button to test functionality
6. **Repeat** from step 1

### Useful Commands
```bash
# Clean build
idf.py clean

# Full clean (removes all build files)
idf.py fullclean

# Build with verbose output
idf.py build -v

# Flash with specific port
idf.py -p /dev/cu.usbserial-XXXXX flash

# Monitor with specific port
idf.py -p /dev/cu.usbserial-XXXXX monitor

# Build and flash in one command
idf.py build flash

# Build, flash, and monitor in one command
idf.py build flash monitor
```

## Technical Support

For technical queries and support:
- **ESP32 Forum:** [esp32.com](https://esp32.com/)
- **GitHub Issues:** [https://github.com/espressif/esp-idf/issues](https://github.com/espressif/esp-idf/issues)
- **ESP-IDF Documentation:** [https://docs.espressif.com/projects/esp-idf/](https://docs.espressif.com/projects/esp-idf/)
- **Scryfall API Documentation:** [https://scryfall.com/docs/api](https://scryfall.com/docs/api)
