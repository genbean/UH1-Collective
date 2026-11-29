#include "uitest.h"
#include <QCoreApplication>
#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFocusEvent>
#include <QGroupBox>
#include <QKeyEvent>
#include <QPushButton>
#include <QTabWidget>
#include <QRandomGenerator>
#include <QThread>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include "as5600i2chelper.h"
#include "deviceconfig.h"
#include "global.h"
#include "boardconfig.h"
#include "buttonlogical.h"
#include "configtofile.h"
#include "helisrboard.h"
#include "mainwindow.h"
#include "shared/helisr_defaults.h"

namespace
{
void out(const QString &text)
{
    fputs(qPrintable(text + "\n"), stdout);
    fflush(stdout);
}

// ------------------------------------------------------- random settings --
// Values the pages can show: the ranges of their controls and the board's rules.
dev_config_t randomConfig(QRandomGenerator &rng)
{
    auto r = [&](int lo, int hi) { return int(rng.bounded(lo, hi + 1)); };
    dev_config_t c;
    hsr_config_defaults(&c);

    // name: printable ASCII, sometimes all 26 characters (no terminating NUL)
    memset(c.device_name, 0, sizeof(c.device_name));
    int len = rng.bounded(4) == 0 ? HSR_NAME_LEN : r(1, HSR_NAME_LEN - 1);
    for (int i = 0; i < len; ++i) c.device_name[i] = char(r(' ', '~'));
    c.vid = quint16(r(1, 0xFFFF));
    c.pid = quint16(r(1, 0xFFFF));
    c.exchange_period_ms = uint8_t(r(2, 255));
    c.button_debounce_ms = uint16_t(r(0, 65535));
    c.a2b_debounce_ms = uint16_t(r(0, 65535));
    c.encoder_press_time_ms = uint8_t(r(0, 255));
    c.button_timer1_ms = uint16_t(r(0, 65535));
    c.button_timer2_ms = uint16_t(r(0, 65535));
    c.button_timer3_ms = uint16_t(r(0, 65535));
    c.button_polling_interval_ticks = uint8_t(r(1, 20));
    c.encoder_polling_interval_ticks = uint8_t(r(1, 20));

    // spare pins the board has (it has no pin 14)
    for (int i = 0; i < HSR_SPARE_PINS; ++i) {
        if (HsrBoard::spareExists(i) == false) {
            c.pins[i] = PIN_NOT_USED;
            continue;
        }
        QVector<int> funcs = {PIN_NOT_USED, PIN_BUTTON_GND, PIN_BUTTON_VCC, PIN_LED_SINGLE};
        if (HsrBoard::spareIsAnalog(i)) funcs << PIN_AXIS_ANALOG;
        if (HsrBoard::spareIsPwm(i)) funcs << PIN_LED_PWM;
        c.pins[i] = pin_func_t(funcs[rng.bounded(int(funcs.size()))]);
    }

    // axis ranges: at most 37 in all
    int ranges = 0;
    int a2b[HSR_MAX_AXES];
    for (int a = 0; a < HSR_MAX_AXES; ++a) {
        int cnt = rng.bounded(3) == 0 ? r(1, 12) : 0;
        cnt = qMin(cnt, HSR_MAX_A2B_BUTTONS - ranges);
        ranges += cnt;
        a2b[a] = cnt;
        axis_to_buttons_t &t = c.axes_to_buttons[a];
        t.buttons_cnt = uint8_t(cnt);
        memset(t.points, 0, sizeof(t.points));
        if (cnt > 0) {
            // increasing points, as the slider keeps them
            int prev = r(0, 20);
            for (int j = 0; j <= cnt; ++j) {
                t.points[j] = uint8_t(qMin(prev, 255));
                prev += r(1, 255 / (cnt + 1));
            }
        } else {
            t.points[1] = 255;
        }
    }

    // axes
    QVector<int> sources = {SOURCE_NO, SOURCE_ENCODER};
    for (int s = 0; s < HSR_ANALOG_SOURCES; ++s) {
        if (HsrBoard::analogSourceAvailable(s, c.pins)) sources << s;
    }
    for (int a = 0; a < HSR_MAX_AXES; ++a) {
        axis_config_t &x = c.axis_config[a];
        x.calib_min = int16_t(r(AXIS_MIN_VALUE, -1));
        x.calib_max = int16_t(r(1, AXIS_MAX_VALUE));
        x.is_centered = uint8_t(r(0, 1));
        // the page keeps the centre half-way unless it's set by hand
        x.calib_center = int16_t(x.is_centered ? r(x.calib_min, x.calib_max) : (x.calib_max + x.calib_min) / 2);
        x.out_enabled = uint8_t(r(0, 1));
        x.inverted = uint8_t(r(0, 1));
        x.function = uint8_t(r(0, 3));
        x.filter = uint8_t(r(0, 7));
        for (int p = 0; p < 11; ++p) x.curve_shape[p] = int8_t(r(-100, 100));
        x.resolution = uint8_t(r(0, 15));
        x.channel = uint8_t(r(0, HSR_MAX_ENCODERS - 1));
        x.deadband_size = uint8_t(r(0, 127));
        x.is_dynamic_deadband = uint8_t(r(0, 1));
        x.source_main = axis_source_t(sources[rng.bounded(int(sources.size()))]);
        x.source_secondary = uint8_t(r(0, 7));
        x.offset_angle = uint8_t(r(0, 24));
        x.button1 = int8_t(r(-1, HSR_MAX_BUTTONS - 1));
        x.button2 = int8_t(r(-1, HSR_MAX_BUTTONS - 1));
        x.button3 = int8_t(r(-1, HSR_MAX_BUTTONS - 1));
        x.divider = uint8_t(r(0, 255));
        x.button1_type = uint8_t(r(0, 5));
        x.button2_type = uint8_t(r(0, 3));
        x.button3_type = uint8_t(r(0, 5));
        x.prescaler = uint8_t(r(0, 255));
    }

    // buttons: inputs that exist; at most 8 of each encoder input type
    QVector<HsrBoard::PhysInput> phys = HsrBoard::physicalInputs(c.pins, a2b);
    int encA = 0, encB = 0;
    for (int i = 0; i < HSR_MAX_BUTTONS; ++i) {
        button_t &b = c.buttons[i];
        b.physical_num = int8_t(rng.bounded(5) == 0 ? -1 : phys[rng.bounded(int(phys.size()))].phys);
        int type;
        do {
            type = r(0, SWITCH_CENTER);
        } while ((type == ENCODER_INPUT_A && encA >= HSR_MAX_ENCODERS) || (type == ENCODER_INPUT_B && encB >= HSR_MAX_ENCODERS));
        encA += type == ENCODER_INPUT_A;
        encB += type == ENCODER_INPUT_B;
        b.type = uint8_t(type);
        b.shift_modificator = uint8_t(r(0, HSR_MAX_SHIFTS));
        b.is_inverted = uint8_t(r(0, 1));
        b.is_disabled = uint8_t(r(0, 1));
        b.delay_timer = uint8_t(r(0, 3));
        b.press_timer = uint8_t(r(0, 3));
    }
    for (int i = 0; i < HSR_MAX_SHIFTS; ++i) c.shift_config[i].button = int8_t(r(-1, HSR_MAX_BUTTONS - 1));
    for (int i = 0; i < HSR_MAX_ENCODERS; ++i) c.encoders[i] = encoder_t(r(0, 2));

    // LEDs
    for (int ch = 0; ch < HSR_MAX_PWM; ++ch) {
        c.led_pwm_config[ch].duty_cycle = uint8_t(r(0, 100));
        c.led_pwm_config[ch].axis_num = uint8_t(r(0, 7));
        c.led_pwm_config[ch].is_axis = uint8_t(r(0, 1));
    }
    for (int i = 0; i < HSR_MAX_LEDS; ++i) {
        c.leds[i].input_num = int8_t(r(-1, HSR_MAX_BUTTONS - 1));
        c.leds[i].type = uint8_t(r(0, 1));
        int t = r(0, 4);
        c.leds[i].timer = uint8_t(t == 4 ? 15 : t);
    }
    for (int i = 0; i < 4; ++i) c.led_timer_ms[i] = uint16_t(r(0, 65535));
    return c;
}

// Parts the firmware never reads, so the pages needn't keep them.
void normalize(dev_config_t &c)
{
    c.config_version = HSR_CONFIG_VERSION;
    for (int a = 0; a < HSR_MAX_AXES; ++a) {
        axis_to_buttons_t &t = c.axes_to_buttons[a];
        int cnt = qMin<int>(t.buttons_cnt, HSR_A2B_POINTS - 1);
        for (int j = cnt > 0 ? cnt + 1 : 0; j < HSR_A2B_POINTS; ++j) t.points[j] = 0;
        c.axis_config[a].reserved0 = 0;
        c.axis_config[a].reserved1 = 0;
    }
    for (int ch = 0; ch < HSR_MAX_PWM; ++ch) c.led_pwm_config[ch].reserved = 0;
    for (int i = 0; i < HSR_MAX_LEDS; ++i) c.leds[i].reserved = 0;
}

// ------------------------------------------------- naming a byte offset --
QString describe(int off)
{
#define AT(member) int(offsetof(dev_config_t, member))
#define SIZE(member) int(sizeof(((dev_config_t *)nullptr)->member))
#define IN(member) (off >= AT(member) && off < AT(member) + SIZE(member))
    auto elem = [&](int base, int size, const char *name) {
        int i = (off - base) / size;
        return QPair<QString, int>(QStringLiteral("%1[%2]").arg(name).arg(i), (off - base) % size);
    };
    if (IN(config_version)) return "config_version";
    if (IN(device_name)) return QStringLiteral("device_name[%1]").arg(off - AT(device_name));
    if (IN(button_debounce_ms)) return "button_debounce_ms";
    if (IN(encoder_press_time_ms)) return "encoder_press_time_ms";
    if (IN(exchange_period_ms)) return "exchange_period_ms";
    if (IN(pins)) return QStringLiteral("pins[%1] (%2)").arg(off - AT(pins)).arg(HsrBoard::spareName(off - AT(pins)));
    if (IN(axis_config)) {
        auto e = elem(AT(axis_config), sizeof(axis_config_t), "axis_config");
        static const char *const f[30] = {"calib_min", "calib_min", "calib_center", "calib_center", "calib_max", "calib_max",
            "out_enabled/inverted/is_centered/function/filter", "curve_shape[0]", "curve_shape[1]", "curve_shape[2]",
            "curve_shape[3]", "curve_shape[4]", "curve_shape[5]", "curve_shape[6]", "curve_shape[7]", "curve_shape[8]",
            "curve_shape[9]", "curve_shape[10]", "resolution/channel", "deadband_size/is_dynamic_deadband", "source_main",
            "source_secondary/offset_angle", "button1", "button2", "button3", "divider", "reserved0",
            "button1_type/button2_type/button3_type", "prescaler", "reserved1"};
        return e.first + "." + f[e.second];
    }
    if (IN(buttons)) {
        auto e = elem(AT(buttons), sizeof(button_t), "buttons");
        static const char *const f[3] = {"physical_num", "type/shift_modificator", "is_inverted/is_disabled/delay_timer/press_timer"};
        return e.first + "." + f[e.second];
    }
    if (IN(button_timer1_ms)) return "button_timer1_ms";
    if (IN(button_timer2_ms)) return "button_timer2_ms";
    if (IN(button_timer3_ms)) return "button_timer3_ms";
    if (IN(a2b_debounce_ms)) return "a2b_debounce_ms";
    if (IN(axes_to_buttons)) {
        auto e = elem(AT(axes_to_buttons), sizeof(axis_to_buttons_t), "axes_to_buttons");
        return e.first + (e.second < HSR_A2B_POINTS ? QStringLiteral(".points[%1]").arg(e.second) : QString(".buttons_cnt"));
    }
    if (IN(shift_config)) return QStringLiteral("shift_config[%1]").arg(off - AT(shift_config));
    if (IN(vid)) return "vid";
    if (IN(pid)) return "pid";
    if (IN(led_pwm_config)) {
        auto e = elem(AT(led_pwm_config), sizeof(led_pwm_config_t), "led_pwm_config");
        return e.first + (e.second == 0 ? ".duty_cycle" : ".axis_num/is_axis");
    }
    if (IN(leds)) {
        auto e = elem(AT(leds), sizeof(led_config_t), "leds");
        return e.first + (e.second == 0 ? ".input_num" : ".type/timer");
    }
    if (IN(led_timer_ms)) return QStringLiteral("led_timer_ms[%1]").arg((off - AT(led_timer_ms)) / 2);
    if (IN(encoders)) return QStringLiteral("encoders[%1]").arg(off - AT(encoders));
    if (IN(button_polling_interval_ticks)) return "button_polling_interval_ticks";
    if (IN(encoder_polling_interval_ticks)) return "encoder_polling_interval_ticks";
    return QStringLiteral("offset %1").arg(off);
#undef AT
#undef SIZE
#undef IN
}

void settle()
{
    // queued updates (the board page's rebuild of the other pages) run here
    for (int i = 0; i < 5; ++i) {
        QCoreApplication::processEvents();
    }
}
}

namespace
{
// Waits until the window's Read button is enabled: a compatible device is
// connected and no transfer is running.
bool waitReady(QPushButton *read, int timeoutMs)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        if (read->isEnabled()) return true;
        QThread::msleep(10);
    }
    return false;
}

// With a device: the window's own Write and Read buttons, the device's
// restart and the reconnection, then the original settings put back.
int deviceTest(MainWindow &window, QRandomGenerator &rng)
{
    QPushButton *read = window.findChild<QPushButton *>("pushButton_ReadConfig");
    QPushButton *write = window.findChild<QPushButton *>("pushButton_WriteConfig");
    if (!read || !write || waitReady(read, 10000) == false) {
        out("FAIL: no device ready");
        return 1;
    }
    auto readFromDevice = [&](dev_config_t *cfg) {
        memset(&gEnv.pDeviceConfig->config, 0, sizeof(dev_config_t));
        read->click();
        if (waitReady(read, 15000) == false) return false;
        *cfg = gEnv.pDeviceConfig->config;
        return true;
    };
    auto writeToDevice = [&](const dev_config_t &cfg) {
        gEnv.pDeviceConfig->config = cfg;
        window.UiReadFromConfig();
        settle();
        write->click();
        QThread::msleep(100);
        return waitReady(read, 20000);      // written, restarted, reconnected
    };

    dev_config_t original;
    if (readFromDevice(&original) == false) { out("FAIL: Read button"); return 1; }
    out("Read the device's settings with the Read button.");

    dev_config_t expected = randomConfig(rng);
    expected.vid = original.vid;            // keep the board where Windows knows it
    expected.pid = original.pid;
    expected.exchange_period_ms = 5;
    if (writeToDevice(expected) == false) { out("FAIL: Write button / reconnect"); return 1; }
    out("Wrote random settings with the Write button; the device restarted and reconnected.");
    dev_config_t got;
    if (readFromDevice(&got) == false) { out("FAIL: read back"); return 1; }
    normalize(expected);
    normalize(got);
    int diffs = 0;
    const uint8_t *e = reinterpret_cast<const uint8_t *>(&expected);
    const uint8_t *g = reinterpret_cast<const uint8_t *>(&got);
    for (int off = 0; off < int(sizeof(dev_config_t)); ++off) {
        if (e[off] != g[off] && diffs++ < 25) {
            out(QStringLiteral("  %1: expected 0x%2, got 0x%3").arg(describe(off))
                    .arg(e[off], 2, 16, QChar('0')).arg(g[off], 2, 16, QChar('0')));
        }
    }
    out(diffs ? QStringLiteral("FAIL: %1 byte(s) differ after the device round trip").arg(diffs)
              : QStringLiteral("Read back identical through the device: OK"));

    if (writeToDevice(original) == false) { out("FAIL: restoring the original settings"); return 1; }
    dev_config_t restored;
    if (readFromDevice(&restored) == false) { out("FAIL: read after restore"); return 1; }
    normalize(original);
    normalize(restored);
    bool same = memcmp(&original, &restored, sizeof(original)) == 0;
    out(same ? "Original settings restored: OK" : "FAIL: restored settings differ");
    return diffs == 0 && same ? 0 : 1;
}


// Shows settings on every page and writes them back; returns the bytes that changed.
QStringList throughPages(MainWindow &window, dev_config_t expected)
{
    gEnv.pDeviceConfig->config = expected;
    window.UiReadFromConfig();
    settle();

    // anything a page doesn't write keeps this pattern and shows up below
    memset(&gEnv.pDeviceConfig->config, 0x5A, sizeof(dev_config_t));
    window.UiWriteToConfig(false);
    dev_config_t got = gEnv.pDeviceConfig->config;

    normalize(expected);
    normalize(got);
    const uint8_t *e = reinterpret_cast<const uint8_t *>(&expected);
    const uint8_t *g = reinterpret_cast<const uint8_t *>(&got);
    QStringList diffs;
    for (int off = 0; off < int(sizeof(dev_config_t)); ++off) {
        if (e[off] != g[off]) {
            diffs << QStringLiteral("  %1: expected 0x%2, got 0x%3").arg(describe(off))
                         .arg(e[off], 2, 16, QChar('0')).arg(g[off], 2, 16, QChar('0'));
        }
    }
    return diffs;
}
}

// The AS5600 helper's decoding of a SENSOR_DEBUG reply (no device needed):
// what each line says for known registers, and when the hints appear.
static QStringList diagnosticsDecoding()
{
    QStringList fails;
    auto expect = [&](const QStringList &lines, const QString &text, bool wanted = true) {
        if (lines.join('\n').contains(text) != wanted) {
            fails << QStringLiteral("  %1 \"%2\" in:\n    %3").arg(wanted ? "missing" : "unexpected", text,
                                                              lines.join("\n    "));
        }
    };
    // AX1: ZPOS 3412, MPOS 3801, CONF 0, MD, raw 3602, angle 2002, AGC 131, MAGNITUDE 1650
    hsr_sensor_debug_t d = {0, HSR_SENSOR_OK, 0x04, {0, 0x0D, 0x54, 0x0E, 0xD9, 0, 0, 0, 0}, {0x20, 0x0E, 0x12, 0x07, 0xD2},
                            {131, 0x06, 0x72}, {1, 0, 0, 0, 118, 152}};
    hsr_sensor_range_t saved = {3412, 3801};
    QStringList lines = As5600I2cHelper::debugLines(d, &saved);
    expect(lines, "control 0x04 (connected)");
    expect(lines, "ZMCO   0: never burnt");
    expect(lines, "ZPOS 3412 (299.9°)  MPOS 3801 (334.1°)  MANG 0  = the saved range");
    expect(lines, "CONF   0x0000: normal power, hysteresis 0, output analog 0-100% (115 Hz), slow filter 16x, fast filter off, watchdog off");
    expect(lines, "STATUS 0x20: MD magnet detected");
    expect(lines, "RAW ANGLE 3602 (316.6°)  ANGLE 2002");
    expect(lines, "AGC 131 of 255  MAGNITUDE 1650");
    expect(lines, "range written 1, lost 0, magnet faults 0, AGC 118-152, last failure: none");
    QStringList hints = As5600I2cHelper::debugHints(d);
    expect(hints, "AGC moved by 34");
    expect(hints, "restarted", false);
    expect(hints, "weak", false);

    // burnt twice, CONF with watchdog, 2x filter and LPM3, a range not the saved one, weak magnet, a restart
    d.conf_regs[0] = 2;
    d.conf_regs[7] = 0x23;
    d.conf_regs[8] = 0x03;
    d.out_regs[0] = 0x30;
    d.mag_regs[0] = 250;
    d.counters = {3, 1, 4, HSR_SENSOR_NO_SENSOR, 240, 252};
    saved = {100, 1100};
    lines = As5600I2cHelper::debugLines(d, &saved);
    expect(lines, "ZMCO   2: start/stop burnt into the chip 2 time(s)");
    expect(lines, "(saved: 100, 1100)");
    expect(lines, "CONF   0x2303: LPM3 power");
    expect(lines, "slow filter 2x");
    expect(lines, "watchdog on (HeliSR sets 0)");
    expect(lines, "ML too weak");
    expect(lines, "last failure: no sensor");
    hints = As5600I2cHelper::debugHints(d);
    expect(hints, "the field is weak");
    expect(hints, "restarted 1 time(s)");
    expect(hints, "out of range 4 times");
    expect(hints, "AGC moved", false);
    QStringList whole = As5600I2cHelper::debugLines(d, nullptr);
    expect(whole, "saved", false);

    // nothing behind the switch; no switch at all
    hsr_sensor_debug_t none = {};
    none.port = 2;
    none.result = HSR_SENSOR_NO_SENSOR;
    none.switch_control = 0x08;
    none.counters.agc_min = 255;
    lines = As5600I2cHelper::debugLines(none, nullptr);
    expect(lines, "AX3 (J13), switch channel 3: control 0x08 (connected)");
    expect(lines, "Nothing answers at 0x36");
    expect(lines, "ZPOS", false);
    expect(lines, "AGC -,");
    none.result = HSR_SENSOR_NO_SWITCH;
    none.switch_control = 0;
    expect(As5600I2cHelper::debugLines(none, nullptr), "Nothing read.");
    expect(As5600I2cHelper::debugHints(none), "AGC", false);
    return fails;
}

// The Board page as a picture, its I2C helper shown with made-up readings (the
// window is told a device is there): a way to look at the page, not a test of it.
static int screenshot(MainWindow &window, const QString &file)
{
    {
        DeviceConfig *d = gEnv.pDeviceConfig;
        d->info.board_id = HSR_BOARD_ID;
        d->sensorConfig = {HSR_SENSOR_CONFIG_VERSION, 100, {{3412, 3801}, {0, 0}, {0, 0}, {310, 1250}}};
        hsr_sensor_status_t &s = d->sensorStatus;
        s = {};
        s.i2c_khz = 100;
        s.port[0] = {HSR_SENSOR_OK, HSR_SENSOR_RANGE_OK, 0x20, 131, 3602, 2002, 0};
        s.port[1] = {HSR_SENSOR_NO_SENSOR, 0, 0, 0, 0, 0, 0};
        s.port[2] = {HSR_SENSOR_NO_SENSOR, 0, 0, 0, 0, 0, 0};
        s.port[3] = {HSR_SENSOR_MAGNET_WEAK, HSR_SENSOR_RANGE_OK, 0x30, 255, 702, 1700, 3};
        for (int i = 0; i < HSR_AX_INPUTS; ++i) d->paramsReport.analog_inputs[i] = uint16_t(s.port[i].angle * HSR_RAW_MAX / 4095);
        d->paramsReport.analog_inputs_a2a3[0] = 1234;
        window.boardConfig()->setDeviceConnected(true);
        window.boardConfig()->sensorConfigReceived(true);
        window.boardConfig()->sensorStatusReceived();
        window.boardConfig()->updateLiveData();
        // AX1's diagnostics: its registers as read, and an AGC that moved as it turned
        if (QGroupBox *diag = window.findChild<QGroupBox *>("sensorDiagnostics")) {
            diag->setChecked(true);
            d->sensorDebug = {0, HSR_SENSOR_OK, 0x04, {0, 0x0D, 0x54, 0x0E, 0xD9, 0, 0, 0, 0}, {0x20, 0x0E, 0x12, 0x07, 0xD2},
                              {131, 0x06, 0x72}, {1, 0, 0, 0, 118, 152}};
            window.boardConfig()->sensorDebugReceived(true);
        }
    }
    QTabWidget *tabs = window.findChild<QTabWidget *>("tabWidget");
    QWidget *page = window.findChild<QWidget *>("tab_PinConfig");
    if (tabs && page) tabs->setCurrentWidget(page);
    window.resize(1500, 820);
    window.show();
    settle();
    QThread::msleep(300);
    settle();
    bool ok = window.grab().save(file);
    out(ok ? "Saved " + file : "FAIL: couldn't save " + file);
    return ok ? 0 : 1;
}

// The Buttons page's Physical drop-downs used the way a person does, many times:
// click a row's box (its focus moves there from the last one), the list opens,
// an item is picked with Enter and the list closes, while live data lights rows.
// Focus events are sent as well as asked for, so the test is the same when the
// window isn't the active one.
static int comboTest(MainWindow &window, QRandomGenerator &rng, int rounds, const QString &shot)
{
    QTabWidget *tabs = window.findChild<QTabWidget *>("tabWidget");
    QWidget *page = window.findChild<QWidget *>("tab_ButtonConfig");
    if (tabs && page) tabs->setCurrentWidget(page);
    if (QCheckBox *autoSet = window.findChild<QCheckBox *>("checkBox_AutoPhysBut")) autoSet->setChecked(true);
    window.resize(1500, 820);
    window.show();
    window.activateWindow();
    settle();

    QList<QComboBox *> combos = window.findChildren<QComboBox *>("comboBox_PhysicalInput");
    QList<ButtonLogical *> rows = window.findChildren<ButtonLogical *>();
    if (combos.size() < 8 || rows.isEmpty() || combos[0]->count() < 2) {
        out("FAIL: the Buttons page has no Physical drop-downs to use");
        return 1;
    }
    auto focus = [](QComboBox *cb, QEvent::Type type, Qt::FocusReason reason) {
        QFocusEvent e(type, reason);
        QCoreApplication::sendEvent(cb, &e);
    };
    QComboBox *last = nullptr;
    // a click on a box (focus moves there from the last one, the press opens
    // its list), then Enter on an item: the list closes and the choice lands
    auto pick = [&](QComboBox *cb, int item) {
        if (last && last != cb) focus(last, QEvent::FocusOut, Qt::MouseFocusReason);
        cb->setFocus(Qt::MouseFocusReason);
        focus(cb, QEvent::FocusIn, Qt::MouseFocusReason);
        settle();
        cb->showPopup();
        focus(cb, QEvent::FocusOut, Qt::PopupFocusReason);
        settle();
        QAbstractItemView *view = cb->view();
        view->setCurrentIndex(cb->model()->index(item, cb->modelColumn()));
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(view, &enter);
        focus(cb, QEvent::FocusIn, Qt::PopupFocusReason);
        settle();
        if (view->isVisible()) cb->hidePopup();
        // live data: a row lights up or goes dark
        rows[rng.bounded(int(rows.size()))]->setButtonState(rng.bounded(2) == 1);
        settle();
        last = cb;
    };
    for (int n = 0; n < rounds; ++n) {
        QComboBox *cb = combos[rng.bounded(8)];   // the rows on screen
        if (cb->isEnabled()) pick(cb, int(rng.bounded(cb->count())));
    }
    out(QStringLiteral("%1 Physical drop-down picks without a crash").arg(rounds));

    // the Function boxes of the same rows, every function
    QList<QComboBox *> funcs = window.findChildren<QComboBox *>("comboBox_ButtonFunction");
    int funcPicks = 0;
    for (int n = 0; n < rounds && funcs.size() >= 8; ++n) {
        QComboBox *cb = funcs[rng.bounded(8)];
        if (cb->isEnabled() == false) continue;
        pick(cb, int(rng.bounded(cb->count())));
        funcPicks++;
    }
    out(QStringLiteral("%1 Function drop-down picks without a crash").arg(funcPicks));

    // a new row 17 made a Switch center on IN3, as the user guide does it
    if (combos.size() > 16 && funcs.size() > 16) {
        pick(combos[16], qMax(0, combos[16]->findText("IN3")));
        pick(funcs[16], qMax(0, funcs[16]->findText("Switch center")));
        bool ok = combos[16]->currentText() == "IN3" && funcs[16]->currentText() == "Switch center";
        out(ok ? "Row 17 set to IN3, Switch center" : "FAIL: row 17 didn't take IN3, Switch center");
        if (ok == false) return 1;
    }
    if (shot.isEmpty() == false) {
        // the page with the second row's box chosen, as a picture
        if (last && last != combos[1]) focus(last, QEvent::FocusOut, Qt::MouseFocusReason);
        combos[1]->setFocus(Qt::MouseFocusReason);
        focus(combos[1], QEvent::FocusIn, Qt::MouseFocusReason);
        settle();
        QThread::msleep(200);
        settle();
        bool ok = window.grab().save(shot);
        out(ok ? "Saved " + shot : "FAIL: couldn't save " + shot);
        if (ok == false) return 1;
    }
    return 0;
}

bool UiTest::isUiTestCommand(const QStringList &args)
{
    return args.contains("--ui-test") || args.contains("--ui-device-test") || args.contains("--ui-test-file")
           || args.contains("--ui-screenshot") || args.contains("--ui-combo-test");
}

int UiTest::run(MainWindow &window, const QStringList &args)
{
    int i = args.indexOf("--ui-test");
    int count = (i >= 0 && i + 1 < args.size()) ? qMax(1, args[i + 1].toInt()) : 20;
    int s = args.indexOf("--seed");
    quint32 seed = (s >= 0 && s + 1 < args.size()) ? args[s + 1].toUInt() : 1;

    QElapsedTimer t;
    t.start();
    while (window.isInitialized() == false && t.elapsed() < 20000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        QThread::msleep(5);
    }
    if (window.isInitialized() == false) {
        out("FAIL: the pages didn't finish starting");
        return 1;
    }

    QRandomGenerator rng(seed);
    if (args.contains("--ui-device-test")) {
        // once the device has connected
        QPushButton *read = window.findChild<QPushButton *>("pushButton_ReadConfig");
        if (read) waitReady(read, 10000);
        return deviceTest(window, rng);
    }
    settle();
    int shot = args.indexOf("--ui-screenshot");
    if (shot >= 0) {
        return shot + 1 < args.size() ? screenshot(window, args[shot + 1]) : 2;
    }
    int combo = args.indexOf("--ui-combo-test");
    if (combo >= 0) {
        int rounds = combo + 1 < args.size() ? args[combo + 1].toInt() : 0;
        int s = args.indexOf("--ui-combo-shot");
        return comboTest(window, rng, rounds > 0 ? rounds : 300, s >= 0 && s + 1 < args.size() ? args[s + 1] : QString());
    }
    // profiles: every file named after --ui-test-file, until the next option
    int f = args.indexOf("--ui-test-file");
    if (f >= 0) {
        int failedFiles = 0, files = 0;
        for (int k = f + 1; k < args.size() && args[k].startsWith("--") == false; ++k, ++files) {
            dev_config_t expected;
            hsr_config_defaults(&expected);
            if (ConfigToFile::loadDeviceConfigFromFile(nullptr, args[k], expected) == false) {
                out("FAIL: couldn't load " + args[k]);
                failedFiles++;
                continue;
            }
            // a pin the board doesn't have (pin 14) can't come back from its pages
            for (int i = 0; i < HSR_SPARE_PINS; ++i) {
                if (HsrBoard::spareExists(i) == false) expected.pins[i] = PIN_NOT_USED;
            }
            QStringList diffs = throughPages(window, expected);
            out(QStringLiteral("%1: %2").arg(QFileInfo(args[k]).fileName(),
                                             diffs.isEmpty() ? "unchanged through the pages" : "CHANGED"));
            for (int d = 0; d < qMin(int(diffs.size()), 25); ++d) out(diffs[d]);
            failedFiles += !diffs.isEmpty();
        }
        return failedFiles || files == 0 ? 1 : 0;
    }
    int failed = 0;
    QStringList decoding = diagnosticsDecoding();
    out(decoding.isEmpty() ? "AS5600 diagnostics decoded as expected" : "FAIL: AS5600 diagnostics decoding");
    for (const QString &f : decoding) out(f);
    failed += decoding.isEmpty() ? 0 : 1;
    for (int n = 0; n < count; ++n) {
        QStringList diffs = throughPages(window, randomConfig(rng));
        if (diffs.isEmpty()) {
            continue;
        }
        failed++;
        out(QStringLiteral("Setup %1 (seed %2): %3 byte(s) differ").arg(n + 1).arg(seed).arg(diffs.size()));
        for (int d = 0; d < qMin(int(diffs.size()), 25); ++d) out(diffs[d]);
    }
    out(QStringLiteral("%1 of %2 random setups came back unchanged through the pages").arg(count - failed).arg(count));
    return failed ? 1 : 0;
}
