#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "cJSON.h"
#include "esp_log.h"

static const char *TAG = "config";

#define CONFIG_FILE_MAX (16 * 1024)

static const app_config_t DEFAULTS = {
    .lyrics = {
        .font_size = 38,
        .text_color = 0xFFFFFF,
        .chorus_color = 0xFFD54F,
        .comment_color = 0x4FC3F7,
        .scroll_step_percent = 50,
    },
    .midi = {
        .device_name = "Pocket Control BLE",
        .channel = 1,
        .actions = {
            [APP_ACTION_PREVIOUS_SONG] = { MIDI_MSG_CC, 20 },
            [APP_ACTION_NEXT_SONG]     = { MIDI_MSG_CC, 21 },
            [APP_ACTION_SCROLL_UP]     = { MIDI_MSG_CC, 22 },
            [APP_ACTION_SCROLL_DOWN]   = { MIDI_MSG_CC, 23 },
        },
    },
};

static const char *const ACTION_NAMES[APP_ACTION_COUNT] = {
    [APP_ACTION_PREVIOUS_SONG] = "previous_song",
    [APP_ACTION_NEXT_SONG]     = "next_song",
    [APP_ACTION_SCROLL_UP]     = "scroll_up",
    [APP_ACTION_SCROLL_DOWN]   = "scroll_down",
};

static const char *const MSG_TYPE_NAMES[] = {
    [MIDI_MSG_CC]      = "cc",
    [MIDI_MSG_PROGRAM] = "program",
    [MIDI_MSG_NOTE]    = "note",
};

static app_config_t s_config = DEFAULTS;

/* First problem found while reading the file. */
static char *s_problem;
static size_t s_problem_size;

/* fmt has one %s, filled with what. */
static void problem(const char *fmt, const char *what)
{
    char msg[120];
    snprintf(msg, sizeof(msg), fmt, what);
    if (s_problem[0] == '\0') {
        snprintf(s_problem, s_problem_size, "%s", msg);
    }
    ESP_LOGW(TAG, "%s", msg);
}

const app_config_t *config_get(void)
{
    return &s_config;
}

const char *config_action_name(app_action_t action)
{
    return action < APP_ACTION_COUNT ? ACTION_NAMES[action] : "?";
}

/* ---------- reading ---------- */

/* Optional integer in [min, max]. Leaves *out alone if it's missing or bad. */
static void read_int(const cJSON *obj, const char *key, int min, int max, int *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (item == NULL) {
        return;
    }
    if (!cJSON_IsNumber(item) || item->valuedouble != (double)item->valueint
        || item->valueint < min || item->valueint > max) {
        problem("\"%s\" is out of range", key);
        return;
    }
    *out = item->valueint;
}

static void read_color(const cJSON *obj, const char *key, uint32_t *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (item == NULL) {
        return;
    }
    const char *s = cJSON_GetStringValue(item);
    if (s && *s == '#') {
        s++;
    }
    char *end = NULL;
    unsigned long v = s ? strtoul(s, &end, 16) : 0;
    if (s == NULL || strlen(s) != 6 || *end != '\0') {
        problem("\"%s\" should look like \"#FFD54F\"", key);
        return;
    }
    *out = (uint32_t)v;
}

static void read_font_size(const cJSON *lyrics)
{
    int size = s_config.lyrics.font_size;
    read_int(lyrics, "font_size", 1, 200, &size);
    static const uint8_t sizes[] = CONFIG_FONT_SIZES;
    uint8_t best = sizes[0];
    for (size_t i = 0; i < sizeof(sizes); i++) {
        if (abs(sizes[i] - size) < abs(best - size)) {
            best = sizes[i];
        }
    }
    if (best != size) {
        problem("\"font_size\" can be 28, 34, 38 or 48%s", "");
    }
    s_config.lyrics.font_size = best;
}

static void read_binding(const cJSON *midi, app_action_t action)
{
    const char *key = ACTION_NAMES[action];
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(midi, key);
    if (item == NULL) {
        return;
    }
    if (!cJSON_IsObject(item)) {
        problem("\"%s\" should be like {\"type\": \"cc\", \"number\": 20}", key);
        return;
    }
    midi_binding_t b = s_config.midi.actions[action];
    const cJSON *type = cJSON_GetObjectItemCaseSensitive(item, "type");
    if (type) {
        const char *t = cJSON_GetStringValue(type);
        size_t i = 0;
        while (t && i < sizeof(MSG_TYPE_NAMES) / sizeof(MSG_TYPE_NAMES[0]) && strcasecmp(t, MSG_TYPE_NAMES[i]) != 0) {
            i++;
        }
        if (t == NULL || i == sizeof(MSG_TYPE_NAMES) / sizeof(MSG_TYPE_NAMES[0])) {
            problem("\"%s\": type should be \"cc\", \"program\" or \"note\"", key);
            return;
        }
        b.type = (midi_msg_type_t)i;
    }
    int number = b.number;
    read_int(item, "number", 0, 127, &number);
    b.number = (uint8_t)number;
    s_config.midi.actions[action] = b;
}

static void apply_json(const cJSON *root)
{
    const cJSON *lyrics = cJSON_GetObjectItemCaseSensitive(root, "lyrics");
    if (cJSON_IsObject(lyrics)) {
        read_font_size(lyrics);
        read_color(lyrics, "text_color", &s_config.lyrics.text_color);
        read_color(lyrics, "chorus_color", &s_config.lyrics.chorus_color);
        read_color(lyrics, "comment_color", &s_config.lyrics.comment_color);
        int step = s_config.lyrics.scroll_step_percent;
        read_int(lyrics, "scroll_step_percent", 10, 100, &step);
        s_config.lyrics.scroll_step_percent = (uint8_t)step;
    } else if (lyrics) {
        problem("\"%s\" should be a { } section", "lyrics");
    }

    const cJSON *midi = cJSON_GetObjectItemCaseSensitive(root, "midi");
    if (cJSON_IsObject(midi)) {
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(midi, "device_name");
        if (name) {
            const char *s = cJSON_GetStringValue(name);
            if (s && strlen(s) < sizeof(s_config.midi.device_name)) {   // "" = any BLE MIDI device
                strcpy(s_config.midi.device_name, s);
            } else {
                problem("\"%s\" should be the controller's Bluetooth name", "device_name");
            }
        }
        int channel = s_config.midi.channel;
        read_int(midi, "channel", 0, 16, &channel);
        s_config.midi.channel = (uint8_t)channel;
        const cJSON *ignore = cJSON_GetObjectItemCaseSensitive(midi, "ignore_cc_value_0");
        if (cJSON_IsBool(ignore)) {
            s_config.midi.ignore_cc_value_0 = cJSON_IsTrue(ignore);
        } else if (ignore) {
            problem("\"%s\" should be true or false", "ignore_cc_value_0");
        }
        for (int a = 0; a < APP_ACTION_COUNT; a++) {
            read_binding(midi, (app_action_t)a);
        }
    } else if (midi) {
        problem("\"%s\" should be a { } section", "midi");
    }
}

/* ---------- writing the default file ---------- */

/* Put item at key in obj, replacing what was there (keeps the key's place). */
static void set_item(cJSON *obj, const char *key, cJSON *item)
{
    if (cJSON_GetObjectItemCaseSensitive(obj, key)) {
        cJSON_ReplaceItemInObjectCaseSensitive(obj, key, item);
    } else {
        cJSON_AddItemToObject(obj, key, item);
    }
}

static void set_color(cJSON *obj, const char *key, uint32_t rgb)
{
    char s[8];
    snprintf(s, sizeof(s), "#%06lX", (unsigned long)(rgb & 0xFFFFFF));
    set_item(obj, key, cJSON_CreateString(s));
}

/* The object at key in obj, made (or replaced) if it isn't one. */
static cJSON *section(cJSON *obj, const char *key)
{
    cJSON *s = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!cJSON_IsObject(s)) {
        s = cJSON_CreateObject();
        set_item(obj, key, s);
    }
    return s;
}

/* Write every setting of c into root, leaving any other keys alone. */
static void store_settings(cJSON *root, const app_config_t *c)
{
    cJSON *lyrics = section(root, "lyrics");
    set_item(lyrics, "font_size", cJSON_CreateNumber(c->lyrics.font_size));
    set_color(lyrics, "text_color", c->lyrics.text_color);
    set_color(lyrics, "chorus_color", c->lyrics.chorus_color);
    set_color(lyrics, "comment_color", c->lyrics.comment_color);
    set_item(lyrics, "scroll_step_percent", cJSON_CreateNumber(c->lyrics.scroll_step_percent));

    cJSON *midi = section(root, "midi");
    set_item(midi, "device_name", cJSON_CreateString(c->midi.device_name));
    set_item(midi, "channel", cJSON_CreateNumber(c->midi.channel));
    set_item(midi, "ignore_cc_value_0", cJSON_CreateBool(c->midi.ignore_cc_value_0));
    for (int a = 0; a < APP_ACTION_COUNT; a++) {
        cJSON *b = cJSON_CreateObject();
        cJSON_AddStringToObject(b, "type", MSG_TYPE_NAMES[c->midi.actions[a].type]);
        cJSON_AddNumberToObject(b, "number", c->midi.actions[a].number);
        set_item(midi, ACTION_NAMES[a], b);
    }
}

/* Write root to CONFIG_PATH: to a temporary file first, then swap it in. */
static esp_err_t write_json(const cJSON *root)
{
    char *text = cJSON_Print(root);
    if (text == NULL) {
        return ESP_ERR_NO_MEM;
    }
    const char *tmp = CONFIG_PATH ".tmp";
    esp_err_t err = ESP_FAIL;
    FILE *f = fopen(tmp, "w");
    if (f) {
        bool ok = fputs(text, f) >= 0 && fputs("\n", f) >= 0;
        ok = (fflush(f) == 0) && ok;
        ok = (fsync(fileno(f)) == 0) && ok;
        ok = (fclose(f) == 0) && ok;
        if (ok) {
            unlink(CONFIG_PATH);   // FAT can't rename over a file
            ok = rename(tmp, CONFIG_PATH) == 0;
        } else {
            unlink(tmp);
        }
        err = ok ? ESP_OK : ESP_FAIL;
    }
    free(text);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Can't write %s", CONFIG_PATH);
    }
    return err;
}

static esp_err_t write_defaults(void)
{
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return ESP_ERR_NO_MEM;
    }
    store_settings(root, &DEFAULTS);
    esp_err_t err = write_json(root);
    cJSON_Delete(root);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Wrote a default %s", CONFIG_PATH);
    }
    return err;
}

/* The file's JSON object, or NULL if it's missing or not valid. */
static cJSON *read_json(void)
{
    FILE *f = fopen(CONFIG_PATH, "rb");
    if (f == NULL) {
        return NULL;
    }
    char *text = malloc(CONFIG_FILE_MAX + 1);
    size_t n = text ? fread(text, 1, CONFIG_FILE_MAX + 1, f) : 0;
    fclose(f);
    cJSON *root = NULL;
    if (text && n <= CONFIG_FILE_MAX) {
        text[n] = '\0';
        const char *start = (n >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) ? text + 3 : text;
        root = cJSON_Parse(start);
        if (!cJSON_IsObject(root)) {
            cJSON_Delete(root);
            root = NULL;
        }
    }
    free(text);
    return root;
}

void config_set(const app_config_t *config)
{
    s_config = *config;
}

esp_err_t config_save(void)
{
    if (!storage_is_available()) {
        return ESP_ERR_INVALID_STATE;
    }
    // Keep whatever else is in the file; a file that can't be read is replaced.
    cJSON *root = read_json();
    if (root == NULL) {
        root = cJSON_CreateObject();
        if (root == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }
    store_settings(root, &s_config);
    esp_err_t err = write_json(root);
    cJSON_Delete(root);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Saved %s", CONFIG_PATH);
    }
    return err;
}

/* ---------- public ---------- */

esp_err_t config_load(char *problem_buf, size_t problem_size)
{
    s_config = DEFAULTS;
    s_problem = problem_buf;
    s_problem_size = problem_size;
    s_problem[0] = '\0';

    if (!storage_is_available()) {
        return ESP_ERR_INVALID_STATE;
    }
    FILE *f = fopen(CONFIG_PATH, "rb");
    if (f == NULL) {
        write_defaults();   // a template to edit; the defaults apply either way
        return ESP_OK;
    }
    char *text = malloc(CONFIG_FILE_MAX + 1);
    if (text == NULL) {
        fclose(f);
        return ESP_ERR_NO_MEM;
    }
    size_t n = fread(text, 1, CONFIG_FILE_MAX + 1, f);
    fclose(f);
    if (n > CONFIG_FILE_MAX) {
        free(text);
        problem("%s is too big", "config.json");
        return ESP_ERR_INVALID_SIZE;
    }
    text[n] = '\0';

    const char *start = text;
    if (n >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) {
        start += 3;   // Notepad's BOM
    }
    cJSON *root = cJSON_Parse(start);
    if (!cJSON_IsObject(root)) {
        const char *err = root ? start : cJSON_GetErrorPtr();
        int line = 1;
        for (const char *p = start; err && p < err && *p; p++) {
            line += (*p == '\n');
        }
        char where[24];
        snprintf(where, sizeof(where), "%d", line);
        problem("config.json has a mistake near line %s", where);
        cJSON_Delete(root);
        free(text);
        return ESP_ERR_INVALID_ARG;
    }
    apply_json(root);
    cJSON_Delete(root);
    free(text);

    ESP_LOGI(TAG, "Loaded: font %u, scroll %u%%, MIDI \"%s\" channel %u",
             s_config.lyrics.font_size, s_config.lyrics.scroll_step_percent,
             s_config.midi.device_name, s_config.midi.channel);
    return s_problem[0] ? ESP_ERR_INVALID_ARG : ESP_OK;
}
