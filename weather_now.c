#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <curl/curl.h>

// Define HOURLY_COUNT as a preprocessor constant to ensure fixed-size array allocation.
#define HOURLY_COUNT 4

// --- STRUCTURES AND TYPEDEFS ---

// This structure holds the memory for the incoming API response string.
struct MemoryStruct {
    char *memory;
    size_t size;
};

// --- CALLBACK FUNCTION ---

// libcurl requires a callback function to write the data it receives.
// This function appends incoming data chunks to the MemoryStruct buffer.
static size_t WriteMemoryCallback(void *contents, size_t size, size_t nmemb, void *userp) {
    size_t realsize = size * nmemb;
    struct MemoryStruct *mem = (struct MemoryStruct *)userp;

    // Reallocate memory to fit the new chunk plus a null terminator
    char *ptr = realloc(mem->memory, mem->size + realsize + 1);

    if (ptr == NULL) {
        // out of memory!
        printf("Not enough memory (realloc returned NULL)\n");
        return 0;
    }

    mem->memory = ptr;
    // Copy the new content to the end of the buffer
    memcpy(&(mem->memory[mem->size]), contents, realsize);
    mem->size += realsize;
    mem->memory[mem->size] = 0; // Null terminate the string

    return realsize;
}

// --- HELPER FUNCTION: JSON VALUE EXTRACTION ---

/**
 * Helper function to extract a numeric value based on its key in the JSON string.
 * This function is destructive: it temporarily null-terminates the JSON string to extract the value.
 *
 * @param json_block The start of the JSON block (e.g., "current" or "hourly").
 * @param key The JSON key to search for (e.g., "temperature_2m").
 * @param array_index The index of the array value to extract (-1 for single values).
 * @param original_char_ptr Output: Pointer to the character that was overwritten with '\0'.
 * @param original_value_ptr Output: The original character that was overwritten.
 * @return A pointer to the start of the extracted value string, or NULL if not found.
 */
char *extract_value(char *json_block, const char *key, int array_index, char **original_char_ptr, char *original_value_ptr) {
    char search_key[100];
    // Create the quoted key to search for (e.g., "\"temperature_2m\":")
    snprintf(search_key, sizeof(search_key), "\"%s\":", key);
    size_t key_len = strlen(search_key);

    // Search for the key only within the provided JSON block
    char *key_start = strstr(json_block, search_key);
    
    if (!key_start) {
        *original_char_ptr = NULL;
        *original_value_ptr = '\0';
        return NULL; // Key not found
    }

    char *value_start = key_start + key_len;

    // Skip any leading whitespace/newlines after the colon
    while (*value_start == ' ' || *value_start == '\t' || *value_start == '\n') {
        value_start++;
    }
    
    // --- Handle array indexing (for hourly/daily data) ---
    if (array_index >= 0) {
        if (*value_start == '[') {
            value_start++; // Move past the opening bracket '['
            // Skip any leading whitespace after '['
            while (*value_start == ' ' || *value_start == '\t' || *value_start == '\n') {
                value_start++;
            }
        }

        // Advance to the desired index
        for (int i = 0; i < array_index; i++) {
            char *next_value_start = strchr(value_start, ',');
            if (!next_value_start) {
                // Not enough elements in the array
                *original_char_ptr = NULL; *original_value_ptr = '\0';
                return NULL;
            }
            value_start = next_value_start + 1;
            // Skip any leading whitespace after comma
            while (*value_start == ' ' || *value_start == '\t' || *value_start == '\n') {
                value_start++;
            }
        }
    }
    
    // Safety check: if the value starts with a quote, it's a string ("null", unit, etc.)
    if (*value_start == '"') {
        *original_char_ptr = NULL;
        *original_value_ptr = '\0';
        return NULL; 
    }
        
    // Find the end delimiter: comma, closing brace '}', or closing bracket ']'
    char *value_end = NULL;
    char *end_delimiter = strchr(value_start, ',');
    char *brace_end = strchr(value_start, '}');
    char *bracket_end = strchr(value_start, ']');

    // Find the earliest delimiter
    if (end_delimiter) value_end = end_delimiter;
    if (brace_end && (!value_end || brace_end < value_end)) value_end = brace_end;
    if (bracket_end && (!value_end || bracket_end < value_end)) value_end = bracket_end;

    if (value_end) {
        // CRITICAL: Save the original character and store its pointer, then null-terminate.
        *original_value_ptr = *value_end;
        *original_char_ptr = value_end;
        *value_end = '\0';
        return value_start;
    }

    // Clear the pointers in case of failure
    *original_char_ptr = NULL;
    *original_value_ptr = '\0';
    return NULL;
}

// --- MAIN FUNCTION ---

int main(int argc, char *argv[]) {
    // --- COMPILATION NOTE ---
    // To compile this program, you will need the libcurl development library.
    // On most Linux systems, the command is:
    // gcc weather_now.c -o weather_now -lcurl
    // --------------------------

    if (argc != 3) {
        fprintf(stderr, "Usage: %s <latitude> <longitude>\n", argv[0]);
        fprintf(stderr, "Example (for Pickering, UK): %s 54.24 -0.77\n", argv[0]);
        return 1;
    }

    const char *latitude = argv[1];
    const char *longitude = argv[2];
    // Removed local const int HOURLY_COUNT = 3; as it is now defined globally.

    CURL *curl_handle;
    CURLcode res;
    
    // Initialize the memory struct to hold the response
    struct MemoryStruct chunk;
    chunk.memory = malloc(1);  // Start with 1 byte
    chunk.size = 0;    // No data yet

    // Construct the API URL. Requesting current, hourly (3 hours), and daily data.
    char url[1024]; // Increased buffer size for the longer URL
    // EDITED: Added 'relative_humidity_2m' to the 'hourly' request.
    snprintf(url, sizeof(url),
             // "https://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s&current=temperature_2m,apparent_temperature,relative_humidity_2m,cloud_cover,wind_speed_10m,uv_index&hourly=temperature_2m,apparent_temperature,relative_humidity_2m,cloud_cover,precipitation_probability,uv_index&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max&temperature_unit=celsius&wind_speed_unit=kmh&forecast_days=1&timezone=auto",
             "https://api.open-meteo.com/v1/forecast?latitude=54.25&longitude=-0.7667&daily=sunrise,sunset,precipitation_probability_max,uv_index_max,daylight_duration,sunshine_duration,temperature_2m_max,temperature_2m_min,wind_speed_10m_max,wind_gusts_10m_max&hourly=temperature_2m,relative_humidity_2m,dew_point_2m,precipitation_probability,wind_speed_10m,wind_direction_10m,wind_gusts_10m,visibility,cloud_cover,uv_index,apparent_temperature&models=icon_d2&current=temperature_2m,relative_humidity_2m,wind_speed_10m,wind_gusts_10m,wind_direction_10m,precipitation,cloud_cover&forecast_days=1&wind_speed_unit=mph&forecast_hours=6",
             latitude, longitude);

    curl_global_init(CURL_GLOBAL_ALL);

    // Initialize a curl session
    curl_handle = curl_easy_init();

    if (curl_handle) {
        // Set up the curl request options... 
        curl_easy_setopt(curl_handle, CURLOPT_URL, url);
        curl_easy_setopt(curl_handle, CURLOPT_WRITEFUNCTION, WriteMemoryCallback);
        curl_easy_setopt(curl_handle, CURLOPT_WRITEDATA, (void *)&chunk);
        curl_easy_setopt(curl_handle, CURLOPT_USERAGENT, "libcurl-agent/1.0");

        // Perform the request
        res = curl_easy_perform(curl_handle);

        // Check for errors
        if (res != CURLE_OK) {
            fprintf(stderr, "curl_easy_perform() failed: %s\n", curl_easy_strerror(res));
        } else {
            long http_code = 0;
            curl_easy_getinfo(curl_handle, CURLINFO_RESPONSE_CODE, &http_code);
            
            // 1. Check HTTP Status Code
            if (http_code != 200) {
                fprintf(stderr, "Error: HTTP request failed with status code %ld.\n", http_code);
                if (chunk.size > 0) {
                    // Print the start of the response body for debugging API errors
                    fprintf(stderr, "Response body (first 256 chars):\n%.*s\n", (int)(chunk.size > 256 ? 256 : chunk.size), chunk.memory);
                } else {
                    fprintf(stderr, "No response body received.\n");
                }
            }
            
            // 2. Proceed with parsing only if HTTP 200 is received
            else {
                // --- EXTRACTING AND STORING DATA ---
                
                // Find the start of the 'current', 'hourly', and 'daily' data blocks
                char *current_block_start = strstr(chunk.memory, "\"current\":");
                char *hourly_block_start = strstr(chunk.memory, "\"hourly\":");
                char *daily_block_start = strstr(chunk.memory, "\"daily\":");

                // Variables for current/daily data
                char temp_str[16] = "";
                char feels_like_str[16] = ""; 
                char humidity_str[16] = "";
                char cloud_cover_str[16] = "";
                char wind_speed_str[16] = "";
                char uv_index_str[16] = ""; 
                char temp_high_str[16] = "";
                char temp_low_str[16] = "";
                char rain_chance_str[16] = "";

                // Variables for hourly data (3 hours)
                char hourly_temp_str[HOURLY_COUNT][16] = {0};
                char hourly_feels_like_str[HOURLY_COUNT][16] = {0};
                char hourly_humidity_str[HOURLY_COUNT][16] = {0}; // NEW: For hourly humidity
                char hourly_cloud_cover_str[HOURLY_COUNT][16] = {0};
                char hourly_precip_chance_str[HOURLY_COUNT][16] = {0};
                char hourly_uv_index_str[HOURLY_COUNT][16] = {0};


                // Variables for restoring the JSON structure after destructive parsing
                char *original_char_ptr = NULL; // Pointer to the character that was overwritten with '\0'
                char original_value = '\0';     // The original character that was overwritten
                char *value_ptr = NULL;         // Declared once outside the macro for assignment
                
                if (!current_block_start || !hourly_block_start || !daily_block_start) {
                    fprintf(stderr, "Error: Could not locate 'current', 'hourly', or 'daily' data blocks in API response.\n");
                    fprintf(stderr, "Received data size: %zu bytes.\n", chunk.size);
                    fprintf(stderr, "Received content start (first 256 chars):\n%.*s\n", (int)(chunk.size > 256 ? 256 : chunk.size), chunk.memory);
                } else {
                    
                    // Helper macro to handle the extract, copy, and restore sequence
                    // The 3rd parameter (array_index) is -1 for single values, or the index >= 0 for array values.
                    #define EXTRACT_COPY_RESTORE(block, key, array_index, dest_buffer) \
                        original_char_ptr = NULL; original_value = '\0'; \
                        value_ptr = extract_value(block, key, array_index, &original_char_ptr, &original_value); \
                        if (value_ptr) { \
                            strncpy(dest_buffer, value_ptr, sizeof(dest_buffer) - 1); \
                            dest_buffer[sizeof(dest_buffer) - 1] = '\0'; \
                            if (original_char_ptr) *original_char_ptr = original_value; \
                        } else { \
                            dest_buffer[0] = '\0'; \
                        }

                    // --- Parse Current Data (array_index = -1) ---
                    EXTRACT_COPY_RESTORE(current_block_start, "temperature_2m", -1, temp_str);
                    EXTRACT_COPY_RESTORE(current_block_start, "apparent_temperature", -1, feels_like_str); 
                    EXTRACT_COPY_RESTORE(current_block_start, "relative_humidity_2m", -1, humidity_str);
                    EXTRACT_COPY_RESTORE(current_block_start, "cloud_cover", -1, cloud_cover_str);
                    EXTRACT_COPY_RESTORE(current_block_start, "wind_speed_10m", -1, wind_speed_str);
                    EXTRACT_COPY_RESTORE(current_block_start, "uv_index", -1, uv_index_str);

                    // --- Parse Daily Data (array_index = 0, first element) ---
                    EXTRACT_COPY_RESTORE(daily_block_start, "temperature_2m_max", 0, temp_high_str);
                    EXTRACT_COPY_RESTORE(daily_block_start, "temperature_2m_min", 0, temp_low_str);
                    EXTRACT_COPY_RESTORE(daily_block_start, "precipitation_probability_max", 0, rain_chance_str);

                    // --- Parse Hourly Data (array_index = 0, 1, 2) ---
                    for (int i = 0; i < HOURLY_COUNT; i++) {
                        EXTRACT_COPY_RESTORE(hourly_block_start, "temperature_2m", i, hourly_temp_str[i]);
                        EXTRACT_COPY_RESTORE(hourly_block_start, "apparent_temperature", i, hourly_feels_like_str[i]);
                        EXTRACT_COPY_RESTORE(hourly_block_start, "relative_humidity_2m", i, hourly_humidity_str[i]); // NEW EXTRACTION
                        EXTRACT_COPY_RESTORE(hourly_block_start, "cloud_cover", i, hourly_cloud_cover_str[i]);
                        EXTRACT_COPY_RESTORE(hourly_block_start, "precipitation_probability", i, hourly_precip_chance_str[i]);
                        EXTRACT_COPY_RESTORE(hourly_block_start, "uv_index", i, hourly_uv_index_str[i]);
                    }

                    #undef EXTRACT_COPY_RESTORE


                    // --- Display the results from the safe buffers ---
                    printf("\nWeather Report for Lat: %s, Lon: %s\n", latitude, longitude);
                    printf("----------------------------------------\n");
                    
                    // Current Weather
                    printf("Current Conditions:\n");
                    if (temp_str[0]) printf("  Temperature: %s°C\n", temp_str);
                    if (feels_like_str[0]) printf("  Feels Like: %s°C\n", feels_like_str);
                    if (humidity_str[0]) printf("  Humidity: %s%%\n", humidity_str);
                    if (cloud_cover_str[0]) printf("  Cloud Cover: %s%%\n", cloud_cover_str);
                    if (wind_speed_str[0]) printf("  Wind Speed: %s mph\n", wind_speed_str);
                    if (uv_index_str[0]) printf("  UV Index: %s\n", uv_index_str);
                    
                    printf("----------------------------------------\n");

                    // Daily Forecast
                    printf("Daily Summary:\n");
                    if (temp_high_str[0]) printf("  Daily High: %s°C\n", temp_high_str);
                    if (temp_low_str[0]) printf("  Daily Low: %s°C\n", temp_low_str);
                    if (rain_chance_str[0]) printf("  Chance of Rain (Max): %s%%\n", rain_chance_str);

                    printf("----------------------------------------\n");
                    
                    // Hourly Forecast
                    printf("Hourly Forecast (Next %d Hours):\n", HOURLY_COUNT - 1);
                    for (int i = 1; i < HOURLY_COUNT; i++) {
                        if (hourly_temp_str[i][0]) {
                            printf("  Hour +%d:\n", i);
                            printf("    Temp: %s°C (Feels Like: %s°C)\n", hourly_temp_str[i], hourly_feels_like_str[i]);
                            // EDITED: Added humidity percentage to the output
                            printf("    Humidity: %s%% | Cloud Cover: %s%% | Precipitation Chance: %s%%\n", hourly_humidity_str[i], hourly_cloud_cover_str[i], hourly_precip_chance_str[i]);
                            //printf("    UV Index: %s\n", hourly_uv_index_str[i]);
                        }
                    }
                    printf("----------------------------------------\n");


                    // Final check to report missing data if nothing was found
                    if (!temp_str[0] && !temp_high_str[0] && !hourly_temp_str[0][0]) {
                        fprintf(stderr, "Error: Failed to parse required weather data (all fields empty).\n");
                    }
                }
            }
        }

        // Clean up the curl session
        curl_easy_cleanup(curl_handle);
    }

    // Free the dynamically allocated response buffer
    if (chunk.memory) {
        free(chunk.memory);
    }

    // Clean up libcurl global data
    curl_global_cleanup();

    return 0;
}

