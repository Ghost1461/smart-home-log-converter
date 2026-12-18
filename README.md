# Smart Home Log Converter

A command-line application written in C for converting smart-home device logs from delimited text to a bit-encoded record format and then to structured XML. The application also validates XML documents against an XSD schema.

Originally developed as a group assignment for Data Organization and Management (CME2202) at Dokuz Eylül University in April 2025.

## Features

- Comma-, tab-, and semicolon-delimited input.
- LF, CRLF, and legacy CR line endings.
- Packed, fixed-length records stored as human-readable binary digits.
- JSON-configurable byte-range sorting in ascending or descending order.
- XML generation using libxml2, including grouped device and metric fields.
- 32-bit hexadecimal byte-order representations of event codes.
- XML schema validation and nonzero exit status for invalid documents.

## Data conversion pipeline

```mermaid
flowchart LR
    A[CSV logs] --> B[Packed records]
    B --> C[Bit-encoded DAT]
    C --> D[JSON-configured sorting]
    D --> E[XML document]
    E --> F[XSD validation]
```

Each record contains ten fields: device ID, timestamp, temperature, humidity, status, location, alert level, battery, firmware version and event code.

The DAT format is a text representation of each packed byte as eight binary digits, separated by spaces. It is not a compact raw binary file. The legacy structure occupies 105 bytes per record before text encoding.

## Build

Requirements: GCC or another compatible C99 compiler, GNU Make, pkg-config, json-c and libxml2 development headers and libraries.

On Debian/Ubuntu:

```bash
sudo apt install build-essential pkg-config libjson-c-dev libxml2-dev
make
```

On Windows, use WSL with the same commands, or a compatible GCC environment with the two development libraries installed.

Alternatively:

```bash
gcc -std=c99 -Wall -Wextra -O2 src/log_converter.c -o log_converter $(pkg-config --cflags --libs json-c libxml-2.0)
```

## Usage

Run the commands from the repository root.

```bash
./log_converter -h
```

Convert the recovered CSV dataset to bit-encoded records:

```bash
./log_converter data/recovered_smartlogs.csv rebuilt.dat 1 -separator 1 -opsys 2
```

Convert the original archived DAT file to XML:

```bash
./log_converter data/logdata.dat smartlogs.xml 2 -separator 1 -opsys 2
```

Validate the generated XML:

```bash
./log_converter smartlogs.xml schema/smartlogs.xsd 3 -separator 1 -opsys 2
```

| Argument | Values |
| --- | --- |
| Conversion type | 1: CSV to DAT; 2: DAT to XML; 3: XSD validation |
| Separator | 1: comma (default); 2: tab; 3: semicolon |
| Output line ending | 1: CRLF; 2: LF (default); 3: CR |

Input line endings are detected independently of the output setting. Modern macOS uses LF, not legacy CR.

## Sorting configuration

The included `setupParams.json` sorts records by device ID:

```json
{
  "dataFileName": "data/logdata.dat",
  "keyStart": 0,
  "keyEnd": 6,
  "order": "ASC"
}
```

Offsets are zero-based and inclusive. Sorting compares bytes lexicographically, not interpreted numeric values. Use `DESC` to reverse the order. In mode 2, supply an explicit DAT path or `-` to use the configured `dataFileName`.

### Record layout

| Field | Byte offset | Bytes |
| --- | ---: | ---: |
| device_id | 0 | 8 |
| timestamp | 8 | 25 |
| temperature | 33 | 4 |
| humidity | 37 | 4 |
| status | 41 | 8 |
| location | 49 | 31 |
| alert_level | 80 | 10 |
| battery | 90 | 4 |
| firmware_ver | 94 | 10 |
| event_code | 104 | 1 |

The event code itself occupies one byte. Its XML attributes show the original value expanded to 32 bits and the corresponding byte-reversed representation.

## Dataset and verification

- `data/logdata.dat`: unchanged original assignment artifact, containing 50 records.
- `data/recovered_smartlogs.csv`: reconstructed from the archived DAT file. The original CSV was not supplied. Floating-point values are written with sufficient precision to reproduce the stored representation.

The reconstructed CSV was converted back to DAT and all 5,250 encoded bytes matched the original after ignoring whitespace. Both ASC and DESC XML outputs contained all 50 records and passed the included schema.

Run automated regression tests using Python 3:

```bash
make test
```

The suite tests all nine combinations of delimiters and line endings, byte-for-byte record recovery, ascending and descending sorting, schema validation, malformed inputs, zero values and escaped XML text.

## Repository structure

```text
smart-home-log-converter/
├── data/
│   ├── logdata.dat
│   └── recovered_smartlogs.csv
├── schema/
│   └── smartlogs.xsd
├── src/
│   └── log_converter.c
├── tests/
│   └── test_converter.py
├── setupParams.json
├── Makefile
├── .gitignore
└── README.md
```

## Limitations

- The archived format stores empty numeric fields as zero. The original distinction between missing values and measured zeros cannot be recovered. The revised XML writer emits the stored numeric values, including zero.
- The legacy packed record layout assumes a little-endian host, 32-bit IEEE-754 floats, and fixed-size UTF-8 text buffers. Text field capacities are measured in bytes, not Unicode characters.
- The CSV reader supports unquoted fields only; embedded delimiters and quoted multiline fields are unsupported.
- Sorting operates on byte ranges, not numeric values. The dataset is loaded into memory during XML conversion.
- The original XSD checks device patterns, temperature/humidity/battery ranges, status and alert enumerations, and firmware syntax. It does not fully validate timestamp semantics or the event-code hexadecimal relationships. Validation is against the included schema, not proof of adherence to all assignment requirements.
- This is an educational conversion utility, not a production logging format.

## Authors

- Taha Buğra Küçükenez
- Ayla Shamsi

The portfolio version retains the original record layout, data and schema, and includes targeted corrections to CSV parsing, sorting configuration bounds, XML escaping, zero handling, help output, and validation exit codes.
