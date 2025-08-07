| Supported Targets | ESP32 | ESP32-C2 | ESP32-C3 | ESP32-C5 | ESP32-C6 | ESP32-C61 | ESP32-H2 | ESP32-H21 | ESP32-H4 | ESP32-P4 | ESP32-S2 | ESP32-S3 | Linux |
| ----------------- | ----- | -------- | -------- | -------- | -------- | --------- | -------- | --------- | -------- | -------- | -------- | -------- | ----- |

# Hello World Example

Starts a FreeRTOS task to print "Hello World" and displays chip information.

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

## Quick Start

### 1. Build the Project
```bash
# Set target chip (ESP32, ESP32-S2, ESP32-C3, etc.)
idf.py set-target esp32

# Build the project
idf.py build
```

### 2. Flash to Device
```bash
# Flash the application to your ESP32
idf.py flash
```

### 3. Monitor Output
```bash
# Monitor the serial output (recommended)
idf.py flash monitor
```

**To stop the monitor:** Press `Ctrl+C`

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

### What You'll See

The application will output:
```
Hello world!
This is esp32 chip with 2 CPU core(s), WiFi/BT/BLE, silicon revision v1.1, 4MB embedded flash
Minimum free heap size: 295936 bytes
Restarting in 10 seconds...
Restarting in 9 seconds...
...
Restarting now.
```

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

## Troubleshooting

### Common Issues

1. **"idf.py command not found"**
   - Ensure ESP-IDF environment is loaded: `source ~/.bash_profile`
   - Check that `IDF_PATH` is set correctly

2. **Flash failure**
   - Check USB connection
   - Try a different USB cable
   - Press and hold the BOOT button while flashing
   - Lower baud rate in `menuconfig`

3. **Port not found**
   - Check device manager (Windows) or `ls /dev/cu.*` (macOS/Linux)
   - Install USB-to-UART drivers if needed

4. **Build errors**
   - Clean build: `idf.py fullclean`
   - Rebuild: `idf.py build`

### Getting Help

- **Hardware connection issues:** Run `idf.py -p PORT monitor` and reboot your board
- **Baud rate issues:** Lower the baud rate in `menuconfig`
- **ESP32.com forum:** [https://esp32.com/](https://esp32.com/)
- **GitHub issues:** [https://github.com/espressif/esp-idf/issues](https://github.com/espressif/esp-idf/issues)

## Development Workflow

### Typical Development Cycle
1. **Edit code** in `main/hello_world_main.c`
2. **Build:** `idf.py build`
3. **Flash:** `idf.py flash`
4. **Monitor:** `idf.py monitor`
5. **Repeat** from step 1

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
