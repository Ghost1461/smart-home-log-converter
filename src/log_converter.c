#include <stdio.h>
#include <stdint.h>
#include <ctype.h>
#include <limits.h>
#include <errno.h>
#include <math.h>
#include <libxml/parser.h>
#include <libxml/xmlwriter.h>
#include <libxml/xmlschemas.h>
#include <stdlib.h>
#include <string.h>
#include <json-c/json.h>
#include <libxml/xmlschemastypes.h>

#pragma pack(push,1)//The compiler sometimes adds other bits into the struct, but in our project bit precision is very important
typedef struct {//The equivalent of a line in the csv file will be stored in these variables.
    char device_id[8];
    char timestamp[25];
    float temperature;
    int32_t humidity;
    char status[8];
    char location[31];
    char alert_level[10];
    int32_t battery;
    char firmware_ver[10];
    unsigned char event_code;
} SmartLog;
#pragma pack(pop)

// JSON variables
char dataFileName[100];
int keyStart = 0;//It determines which byte range we will look at when sorting.
int keyEnd = 0;
char order[10];//ASC and DESC

#define MAX_LINE_LENGTH 512


char separator = ','; // Default comma(user can change)
char lineEnding[3] = "\n"; // Default Linux LF(user can change)

//menu screen
void print_menu() {
    printf("\n");
    printf("# Usage:\n");
    printf("./log_converter <input_file> <output_file> <conversion_type> -separator <1|2|3> -opsys <1|2|3> [-h]\n");
    printf("\n");

    printf("# Arguments:\n");
    printf("<input_file>        = Source file to read from\n");
    printf("<output_file>       = Target file to write to (or the XSD file for validation)\n");
    printf("<conversion_type>   =\n");
    printf("  1 → CSV to Binary\n");
    printf("  2 → Binary to XML (sorts using setupParams.json)\n");
    printf("  3 → XML validation with XSD\n");
    printf("-separator <P1>     = Field separator (default 1) (1=comma, 2=tab, 3=semicolon)\n");
    printf("-opsys <P2>         = Output line ending (default 2) (1=windows, 2=linux, 3=legacy CR)\n");
    printf("\n");

    printf("# Optional Flags:\n");
    printf("-h                  Display help message and exit\n");
    printf("\n");

    printf("# Examples:\n");
    printf("./log_converter smartlogs.csv logdata.dat 1 -separator 1 -opsys 2\n");
    printf("./log_converter logdata.dat smartlogs.xml 2 -separator 1 -opsys 2\n");
    printf("./log_converter smartlogs.xml schema/smartlogs.xsd 3 -separator 1 -opsys 2\n");
    printf("./log_converter -h\n");
    printf("\n");
}


// Read parameters from JSON file(setumParams.json)
void read_json_params(const char *filename) {
    struct json_object *parsed_json = json_object_from_file(filename);
    struct json_object *start_obj, *end_obj, *order_obj, *filename_obj;
    if (!parsed_json ||
        !json_object_object_get_ex(parsed_json, "dataFileName", &filename_obj) ||
        !json_object_object_get_ex(parsed_json, "keyStart", &start_obj) ||
        !json_object_object_get_ex(parsed_json, "keyEnd", &end_obj) ||
        !json_object_object_get_ex(parsed_json, "order", &order_obj) ||
        !json_object_is_type(filename_obj, json_type_string) ||
        !json_object_is_type(order_obj, json_type_string) ||
        !json_object_is_type(start_obj, json_type_int) ||
        !json_object_is_type(end_obj, json_type_int)) {
        fprintf(stderr, "Invalid JSON configuration\n");
        if (parsed_json) json_object_put(parsed_json);
        exit(EXIT_FAILURE);
    }
    const char *path = json_object_get_string(filename_obj);
    const char *sort_order = json_object_get_string(order_obj);
    keyStart = json_object_get_int(start_obj);
    keyEnd = json_object_get_int(end_obj);
    if (!*path || strlen(path) >= sizeof(dataFileName) ||
        keyStart < 0 || keyEnd < keyStart || keyEnd >= (int)sizeof(SmartLog) ||
        (strcmp(sort_order, "ASC") && strcmp(sort_order, "DESC"))) {
        fprintf(stderr, "Invalid filename, key range or sort order\n");
        json_object_put(parsed_json);
        exit(EXIT_FAILURE);
    }
    strcpy(dataFileName, path);
    strcpy(order, sort_order);
    json_object_put(parsed_json);
}


//Split a CSV row into individual fields and fill in them into a SmartLog record.
static int copy_field(char *dst, size_t cap, const char *value) {
    if (strlen(value) >= cap) return 0;
    strcpy(dst, value);
    return 1;
}

static int parse_integer(const char *text, int min, int max, int *value, int required) {
    if (!*text && !required) { *value = 0; return 1; }
    char *end;
    errno = 0;
    long n = strtol(text, &end, 10);
    if (errno || end == text || *end || n < min || n > max) return 0;
    *value = (int)n;
    return 1;
}

static int parse_csv_line(char *line, SmartLog *record) {
    char *f[10];
    f[0] = line;
    for (int i = 1; i < 10; i++) {
        char *pos = strchr(f[i-1], separator);
        if (!pos) return 0;
        *pos = 0;
        f[i] = pos + 1;
    }
    if (strchr(f[9], separator) || strlen(f[0]) != 7) return 0;
    for (int i=0; i<7; i++) {
        if (i<3 ? (f[0][i]<'A'||f[0][i]>'Z') : (f[0][i]<'0'||f[0][i]>'9')) return 0;
    }
    memset(record, 0, sizeof(*record));
    if (!copy_field(record->device_id, sizeof(record->device_id), f[0]) ||
        !copy_field(record->timestamp, sizeof(record->timestamp), f[1]) ||
        !copy_field(record->status, sizeof(record->status), f[4]) ||
        !copy_field(record->location, sizeof(record->location), f[5]) ||
        !copy_field(record->alert_level, sizeof(record->alert_level), f[6]) ||
        !copy_field(record->firmware_ver, sizeof(record->firmware_ver), f[8])) return 0;
    if (*f[2]) {
        char *end;
        float v = strtof(f[2], &end);
        if (end == f[2] || *end || !isfinite(v) || v < -30 || v > 60) return 0;
        record->temperature = v;
    }
    int humidity, battery, event;
    if (!parse_integer(f[3],0,100,&humidity,0) ||
        !parse_integer(f[7],0,100,&battery,1) ||
        !parse_integer(f[9],0,255,&event,0)) return 0;
    record->humidity = humidity;
    record->battery = battery;
    record->event_code = (unsigned char)event;
    return 1;
}

// Read LF, CRLF or CR lines without platform-dependent text translation.
static int read_line(FILE *fp, char *line, size_t cap) {
    size_t n = 0;
    int ch;
    while ((ch=fgetc(fp)) != EOF && ch != '\n' && ch != '\r') {
        if (n+1 >= cap) return -1;
        line[n++] = (char)ch;
    }
    if (ch == '\r') {
        int next = fgetc(fp);
        if (next != '\n' && next != EOF) ungetc(next, fp);
    }
    line[n] = 0;
    return n || ch != EOF;
}

//Write each byte of the values ​​we parsed and stored earlier to the binary file in 8-bit binary format.
void convert_csv_to_binary(const char *csv_filename, const char *binary_filename) {
    FILE *csv_fp = fopen(csv_filename, "rb");//opening CSV file for reading
    if (!csv_fp) {
        perror("CSV file can't be opened");
        exit(EXIT_FAILURE);
    }
    FILE *bin_fp = fopen(binary_filename, "wb"); //opening binary file for writing (Human-readable) 
    if (!bin_fp) {
        perror("Binary file can't be opened");
        fclose(csv_fp);
        exit(EXIT_FAILURE);
    }

    char line[MAX_LINE_LENGTH];//store a row
    SmartLog record;

    //Pass the title row
    if (read_line(csv_fp, line, sizeof(line)) != 1) { fprintf(stderr,"Invalid CSV header\n"); fclose(csv_fp); fclose(bin_fp); exit(1); }
    int read_status;

    while ((read_status = read_line(csv_fp, line, sizeof(line))) == 1) {
        if (!*line) continue;
        if (!parse_csv_line(line, &record)) { fprintf(stderr,"Invalid CSV record\n"); fclose(csv_fp); fclose(bin_fp); exit(1); }

        //Write each byte as 1 and 0
        unsigned char *byte_ptr = (unsigned char *)&record;
        for (size_t i = 0; i < sizeof(SmartLog); i++) {
            unsigned char byte = byte_ptr[i];
            for (int bit = 7; bit >= 0; bit--) {
                fputc((byte & (1 << bit)) ? '1' : '0', bin_fp);
            }
            fputc(' ', bin_fp); //Space between each byte
        }
        fprintf(bin_fp, "%s", lineEnding); //Line break at the end of each record
    }
    if (read_status < 0 || ferror(csv_fp)) { fprintf(stderr,"CSV read error or line too long\n"); fclose(csv_fp); fclose(bin_fp); exit(1); }
    fclose(csv_fp);//closing CSV file
    fclose(bin_fp);//closing binary file
    printf("[INFO] Converted successfully CSV to human-readable binary file: %s\n", binary_filename);
}


//Determining which byte range of records to look at based on the values ​​read from JSON
int compare_records(const void *a, const void *b) {
    const SmartLog *recA = (const SmartLog *)a;
    const SmartLog *recB = (const SmartLog *)b;

    //Compares two memory blocks.
    int cmp = memcmp(((const char *)recA) + keyStart, ((const char *)recB) + keyStart, keyEnd - keyStart + 1);
    //This way we can also sort according to other datas.
    if (strcmp(order, "ASC") == 0) {
        return cmp;
    } else {
        return -cmp;
    }
}


//Read data from logdata.dat
SmartLog* read_records_from_binary(const char *filename, int *num_records) {
    FILE *fp = fopen(filename, "r");//opening file
    if (!fp) {
        perror("Binary file can't be opened");
        exit(EXIT_FAILURE);
    }
    //Calculate the file size
    fseek(fp, 0, SEEK_END);
    rewind(fp);

    long bytes_per_record = sizeof(SmartLog);
    long bits_per_record = bytes_per_record * 8; //Total bit
    long total_bits = 0;

    //We will find the actual number of bits without counting spaces and line breaks
    int ch;
    while ((ch = fgetc(fp)) != EOF) {
        if (ch == '0' || ch == '1') {
            total_bits++;
        } else if (!isspace((unsigned char)ch)) { fprintf(stderr,"Invalid bit text\n"); fclose(fp); exit(1); }
    }
    rewind(fp);
    if (!total_bits || total_bits % bits_per_record != 0 || total_bits / bits_per_record > INT_MAX) {
        fprintf(stderr, "The number of bits does not match the record length.\n");
        fclose(fp);
        exit(EXIT_FAILURE);
    }
    *num_records = total_bits / bits_per_record;
    SmartLog *records = malloc((*num_records) * sizeof(SmartLog));//Memory allocation
    if (!records) {
        perror("Memory allocation error");
        fclose(fp);
        exit(EXIT_FAILURE);
    }
    for (int rec_idx = 0; rec_idx < *num_records; rec_idx++) {
        SmartLog temp;
        unsigned char *byte_ptr = (unsigned char *)&temp;//Temporary struct
        for (size_t byte_idx = 0; byte_idx < sizeof(SmartLog); byte_idx++) {
            unsigned char byte = 0;
            for (int bit = 7; bit >= 0; bit--) {
                do {
                    ch = fgetc(fp);
                    if (ch == EOF) {
                        fprintf(stderr, "File ended unexpectedly\n");
                        free(records);
                        fclose(fp);
                        exit(EXIT_FAILURE);
                    }
                } while (ch != '0' && ch != '1'); //Read only 0's and 1's

                if (ch == '1')
                    byte |= (1 << bit);
            }
            byte_ptr[byte_idx] = byte;
        }
        if (!memchr(temp.device_id, 0, sizeof(temp.device_id)) ||
            !memchr(temp.timestamp, 0, sizeof(temp.timestamp)) ||
            !memchr(temp.location, 0, sizeof(temp.location)) ||
            !memchr(temp.status, 0, sizeof(temp.status)) ||
            !memchr(temp.alert_level, 0, sizeof(temp.alert_level)) ||
            !memchr(temp.firmware_ver, 0, sizeof(temp.firmware_ver))) {
            fprintf(stderr,"Unterminated text in record\n");
            free(records); fclose(fp); exit(1);
        }
        records[rec_idx] = temp;//Write to the RAM
    }
    fclose(fp);
    return records;
}


//Transferring records from RAM to XML file.
void write_records_to_xml(const char *xml_filename, SmartLog *records, int num_records) {
    xmlTextWriterPtr writer = xmlNewTextWriterFilename(xml_filename, 0);
    if (!writer) { fprintf(stderr,"Cannot open XML output\n"); exit(1); }
    xmlTextWriterSetIndent(writer, 1);
    xmlTextWriterStartDocument(writer, NULL, "UTF-8", NULL);
    xmlTextWriterStartElement(writer, BAD_CAST "smartlogs");
    for (int i=0; i<num_records; i++) {
        SmartLog *r = &records[i];
        char buf[64];
        xmlTextWriterStartElement(writer, BAD_CAST "entry");
        snprintf(buf,sizeof(buf),"%d",i+1);
        xmlTextWriterWriteAttribute(writer,BAD_CAST "id",BAD_CAST buf);
        xmlTextWriterStartElement(writer,BAD_CAST "device");
        xmlTextWriterWriteElement(writer,BAD_CAST "device_id",BAD_CAST r->device_id);
        xmlTextWriterWriteElement(writer,BAD_CAST "location",BAD_CAST r->location);
        xmlTextWriterWriteElement(writer,BAD_CAST "firmware_ver",BAD_CAST r->firmware_ver);
        xmlTextWriterEndElement(writer);
        xmlTextWriterStartElement(writer,BAD_CAST "metrics");
        if (*r->status) xmlTextWriterWriteAttribute(writer,BAD_CAST "status",BAD_CAST r->status);
        if (*r->alert_level) xmlTextWriterWriteAttribute(writer,BAD_CAST "alert_level",BAD_CAST r->alert_level);
        snprintf(buf,sizeof(buf),"%.9g",(double)r->temperature);
        xmlTextWriterWriteElement(writer,BAD_CAST "temperature",BAD_CAST buf);
        snprintf(buf,sizeof(buf),"%d",(int)r->humidity);
        xmlTextWriterWriteElement(writer,BAD_CAST "humidity",BAD_CAST buf);
        snprintf(buf,sizeof(buf),"%d",(int)r->battery);
        xmlTextWriterWriteElement(writer,BAD_CAST "battery",BAD_CAST buf);
        xmlTextWriterEndElement(writer);
        xmlTextWriterWriteElement(writer,BAD_CAST "timestamp",BAD_CAST r->timestamp);
        xmlTextWriterStartElement(writer,BAD_CAST "event_code");
        unsigned int event = r->event_code, swapped = event << 24;
        snprintf(buf,sizeof(buf),"%08X",event);
        xmlTextWriterWriteAttribute(writer,BAD_CAST "hexBig",BAD_CAST buf);
        snprintf(buf,sizeof(buf),"%08X",swapped);
        xmlTextWriterWriteAttribute(writer,BAD_CAST "hexLittle",BAD_CAST buf);
        snprintf(buf,sizeof(buf),"%u",swapped);
        xmlTextWriterWriteAttribute(writer,BAD_CAST "decimal",BAD_CAST buf);
        snprintf(buf,sizeof(buf),"%u",event);
        xmlTextWriterWriteString(writer,BAD_CAST buf);
        xmlTextWriterEndElement(writer);
        xmlTextWriterEndElement(writer);
    }
    if (xmlTextWriterEndDocument(writer)<0) {
        xmlFreeTextWriter(writer); fprintf(stderr,"XML write failed\n"); exit(1);
    }
    xmlFreeTextWriter(writer);
    printf("[INFO] XML file created successfully: %s\n",xml_filename);
}


//A function very similar to validate.c is used for step 3 of the menu
int validate_xml(const char *XMLFileName, const char *XSDFileName)
{
    int ret = -1;
    xmlDocPtr doc;
    xmlSchemaPtr schema = NULL;
    xmlSchemaParserCtxtPtr ctxt;

    ctxt = xmlSchemaNewParserCtxt(XSDFileName); //Create parsing context for XSD file
    if (ctxt == NULL) {
        fprintf(stderr, "Could not create XSD parser context: %s\n", XSDFileName);
        return -1;
    }

    schema = xmlSchemaParse(ctxt); //Parse XSD file
    xmlSchemaFreeParserCtxt(ctxt);

    if (schema == NULL) {
        fprintf(stderr, "Could not parse XSD schema: %s\n", XSDFileName);
        return -1;
    }

    doc = xmlReadFile(XMLFileName, NULL, XML_PARSE_NONET); //Read XML file
    if (doc == NULL)
    {
        fprintf(stderr, "Could not parse XML file: %s\n", XMLFileName);
        xmlSchemaFree(schema);
        return -1;
    }
    else
    {
        xmlSchemaValidCtxtPtr vctxt; //Validation context


        vctxt = xmlSchemaNewValidCtxt(schema);
        if (vctxt == NULL) {
            fprintf(stderr, "Could not create validation context.\n");
            xmlFreeDoc(doc);
            xmlSchemaFree(schema);
            return -1;
        }

        ret = xmlSchemaValidateDoc(vctxt, doc);

        if (ret == 0) {
            printf("[SUCCESS] %s validates.\n", XMLFileName);
        }
        else if (ret > 0) {
            printf("[FAIL] %s fails to validate.\n", XMLFileName);
        }
        else {
            printf("[ERROR] %s validation generated an internal error.\n", XMLFileName);
        }

        xmlSchemaFreeValidCtxt(vctxt);
        xmlFreeDoc(doc);
    }

    if (schema != NULL) {
        xmlSchemaFree(schema);
    }
    return ret == 0 ? 0 : 1;
}


//argc are the arguments given from the terminal and argv is the content of those arguments.
int main(int argc, char *argv[]) {
    if (argc == 2 && strcmp(argv[1], "-h") == 0) { print_menu(); return 0; }
    uint32_t endian = 1;
    if (sizeof(SmartLog) != 105 || sizeof(float) != 4 || *(unsigned char *)&endian != 1) {
        fprintf(stderr,"This legacy format requires 105-byte little-endian records and 32-bit floats\n"); return 1;
    }
    if (argc < 4) {
        print_menu();
        return 1;
    }

    if (strcmp(argv[1], "-h") == 0) {
        print_menu();
        return 0;
    }

    const char *input_file = argv[1];
    const char *output_file = argv[2];
    int conversion_type = atoi(argv[3]);

    // Separator and Opsys settings
    for (int i = 4; i < argc; i++) {
        if (strcmp(argv[i], "-separator") == 0 && i + 1 < argc) {
            int sep_option = atoi(argv[++i]);
            switch (sep_option) {
                case 1: separator = ','; break;
                case 2: separator = '\t'; break;
                case 3: separator = ';'; break;
                default:
                    printf("Unvalid separator selection.\n");
                    return 1;
            }
        } else if (strcmp(argv[i], "-opsys") == 0 && i + 1 < argc) {
            int opsys_option = atoi(argv[++i]);
            switch (opsys_option) {
                case 1: strcpy(lineEnding, "\r\n"); break; // Windows
                case 2: strcpy(lineEnding, "\n"); break;   // Linux
                case 3: strcpy(lineEnding, "\r"); break;   // MacOS
                default:
                    printf("Unvalid opsys selection.\n");
                    return 1;
            }
        } else { fprintf(stderr,"Unknown or incomplete option\n"); return 1; }
    }

    //We perform the action depending on which conversion_type is selected:
    if (conversion_type == 1) {
        // --- 1: CSV to Binary ---
        printf("\n[INFO] CSV ➔ Binary conversion begining...\n");
        convert_csv_to_binary(input_file, output_file);
        printf("[INFO] CSV ➔ Binary conversion is completed successfully!\n");

    } else if (conversion_type == 2) {
        // --- 2: Binary to XML ---
        printf("\n[INFO] Binary ➔ XML conversion begining...\n");

        read_json_params("setupParams.json"); //Read dataFileName, keyStart, keyEnd, order from JSON

        int num_records = 0;
        SmartLog *records = read_records_from_binary(strcmp(input_file, "-") == 0 ? dataFileName : input_file, &num_records);

        printf("[INFO] Total record number: %d\n", num_records);

        qsort(records, num_records, sizeof(SmartLog), compare_records);

        write_records_to_xml(output_file, records, num_records);

        free(records);

        printf("[INFO] Binary ➔ XML conversion is completed successfully!\n");
    }else if (conversion_type == 3) {
            printf("\n[INFO] XML ➔ XSD validation is beginnig...\n");
        
            return validate_xml(input_file, output_file) == 0 ? 0 : 1;
    }else {
        printf("Invalid conversion_type selection. Only 1, 2 or 3 are valid.\n");
        return 1;
    }

    printf("\nThe programme was completed successfully.\n");
    return 0;
}