#include "cli.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QThread>
#include <QTimer>
#include <cstdio>
#include <cstring>
#include "as5600i2chelper.h"
#include "avrflasher.h"
#include "configtofile.h"
#include "deviceconfig.h"
#include "firmwarefile.h"
#include "global.h"
#include "helisrboard.h"
#include "hiddevice.h"
#include "version.h"
#include "shared/helisr_defaults.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace
{
const QStringList COMMANDS = {"--info", "--read", "--write", "--write-defaults", "--params", "--flash",
                              "--flash-new", "--roundtrip", "--save-defaults", "--hex-info", "--sensors",
                              "--sensor-roundtrip", "--sensor-debug", "--logic", "--help"};

void out(const QString &text)
{
    fputs(qPrintable(text + "\n"), stdout);
    fflush(stdout);
}

// A GUI program has no console: use the caller's, unless the output is redirected.
void attachConsole()
{
#ifdef Q_OS_WIN
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if ((h == nullptr || h == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS)) {
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
    }
#endif
}

// Runs the event loop until done() returns true or timeoutMs passes.
template <typename Done>
bool waitUntil(Done done, int timeoutMs)
{
    QEventLoop loop;
    QTimer poll;
    poll.setInterval(10);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (done()) loop.quit();
    });
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    poll.start();
    timeout.start(timeoutMs);
    if (done() == false) {
        loop.exec();
    }
    return done();
}

QString versionText(uint16_t v)
{
    return QStringLiteral("%1.%2.%3").arg(v >> 8).arg((v >> 4) & 0xF).arg(v & 0xF);
}

// The device worker in its own thread, as in the window.
class Session
{
public:
    explicit Session(int deviceIndex)
        : m_index(deviceIndex)
    {
        m_dev = new HidDevice();
        m_dev->moveToThread(&m_thread);
        QObject::connect(&m_thread, &QThread::started, m_dev, &HidDevice::processData);
        QObject::connect(m_dev, &HidDevice::hidDeviceList, &m_context, [this](const QStringList &names) {
            m_names = names;
            m_dev->setSelectedDevice(names.size() > m_index ? m_index : -1);
        });
        QObject::connect(m_dev, &HidDevice::deviceInfoReceived, &m_context, [this](bool compatible) {
            m_infoCount++;
            m_compatible = compatible;
        });
        QObject::connect(m_dev, &HidDevice::configReceived, &m_context, [this](bool ok) { m_readResult = ok ? 1 : 0; });
        QObject::connect(m_dev, &HidDevice::configSent, &m_context, [this](bool ok) { m_writeResult = ok ? 1 : 0; });
        QObject::connect(m_dev, &HidDevice::bootloaderStarted, &m_context, [this](bool ok) { m_bootResult = ok ? 1 : 0; });
        QObject::connect(m_dev, &HidDevice::paramsPacketReceived, &m_context, [this] { m_paramsCount++; });
        QObject::connect(m_dev, &HidDevice::sensorConfigReceived, &m_context, [this](bool ok) { m_sensorReadResult = ok ? 1 : 0; });
        QObject::connect(m_dev, &HidDevice::sensorConfigSent, &m_context, [this](bool ok) { m_sensorWriteResult = ok ? 1 : 0; });
        QObject::connect(m_dev, &HidDevice::sensorStatusReceived, &m_context, [this] { m_sensorStatusCount++; });
        QObject::connect(m_dev, &HidDevice::sensorDebugReceived, &m_context, [this](bool ok) {
            m_sensorDebugResult = ok ? 1 : 0;
        });
        m_thread.start();
    }

    ~Session()
    {
        m_dev->setIsFinish(true);
        m_thread.quit();
        m_thread.wait();
        delete m_dev;
    }

    //! wait for the (next) INFO answer
    bool connect(int timeoutMs = 6000)
    {
        int before = m_infoCount;
        if (waitUntil([&] { return m_infoCount > before; }, timeoutMs) == false) {
            out(m_names.isEmpty() ? "No HeliSR device found." : "The device didn't answer.");
            return false;
        }
        const hsr_info_t &info = gEnv.pDeviceConfig->info;
        if (m_compatible == false) {
            out(QStringLiteral("Firmware %1 (protocol %2, settings v%3) doesn't match this app (protocol %4, settings v%5).")
                    .arg(versionText(info.firmware_version)).arg(info.protocol_version).arg(info.config_version)
                    .arg(HSR_PROTOCOL_VERSION).arg(HSR_CONFIG_VERSION));
        }
        return true;
    }

    bool read()
    {
        m_readResult = -1;
        m_dev->getConfigFromDevice();
        return waitUntil([&] { return m_readResult >= 0; }, 10000) && m_readResult == 1;
    }

    //! write, then wait for the device to come back after its restart
    bool write()
    {
        m_writeResult = -1;
        int before = m_infoCount;
        m_dev->sendConfigToDevice();
        if (waitUntil([&] { return m_writeResult >= 0; }, 15000) == false || m_writeResult != 1) {
            return false;
        }
        return waitUntil([&] { return m_infoCount > before; }, 10000);
    }

    bool bootloader()
    {
        m_bootResult = -1;
        m_dev->enterBootloader();
        return waitUntil([&] { return m_bootResult >= 0; }, 5000) && m_bootResult == 1;
    }

    //! the AS5600 settings, into DeviceConfig::sensorConfig
    bool readSensors()
    {
        m_sensorReadResult = -1;
        m_dev->readSensorConfig();
        return waitUntil([&] { return m_sensorReadResult >= 0; }, 3000) && m_sensorReadResult == 1;
    }

    //! save AS5600 settings on the board; false if it refused them
    bool writeSensors(const hsr_sensor_config_t &config)
    {
        m_sensorWriteResult = -1;
        m_dev->writeSensorConfig(config);
        return waitUntil([&] { return m_sensorWriteResult >= 0; }, 3000) && m_sensorWriteResult == 1;
    }

    //! wait for this many more AS5600 status reports
    bool sensorStatus(int count, int timeoutMs)
    {
        int target = m_sensorStatusCount + count;
        return waitUntil([&] { return m_sensorStatusCount >= target; }, timeoutMs);
    }

    //! one full read of AX port n's sensor (SENSOR_DEBUG), into DeviceConfig::sensorDebug
    bool sensorDebug(int port, bool clear)
    {
        if (clear) m_dev->clearSensorCounters(port);
        m_sensorDebugResult = -1;
        m_dev->setSensorDebugPort(port);
        bool ok = waitUntil([&] {
            return m_sensorDebugResult == 0 || (m_sensorDebugResult == 1 && gEnv.pDeviceConfig->sensorDebug.port == port);
        }, 3000) && m_sensorDebugResult == 1;
        m_dev->setSensorDebugPort(-1);
        return ok;
    }

    int paramsCount() const { return m_paramsCount; }
    //! fn runs on every live data packet, once it is in DeviceConfig::paramsReport
    template <typename Fn>
    QMetaObject::Connection onParams(Fn fn)
    {
        return QObject::connect(m_dev, &HidDevice::paramsPacketReceived, &m_context, fn);
    }
    bool compatible() const { return m_compatible; }
    QStringList names() const { return m_names; }

private:
    int m_index;
    QThread m_thread;
    HidDevice *m_dev;
    QObject m_context;
    QStringList m_names;
    int m_infoCount = 0;
    bool m_compatible = false;
    int m_readResult = -1;
    int m_writeResult = -1;
    int m_bootResult = -1;
    int m_paramsCount = 0;
    int m_sensorReadResult = -1;
    int m_sensorWriteResult = -1;
    int m_sensorStatusCount = 0;
    int m_sensorDebugResult = -1;
};

// Watches the live data and checks every logical button against its input and
// its function, as the firmware's buttons.cpp works them: Button normal and
// Switch center follow their input(s) once the press time is over; the toggle
// switch types give one pulse per flip in their direction and are off between.
// Flip the switches while it runs.
int logicCheck(Session &s, int seconds)
{
    if (s.read() == false) {
        out("Reading the settings failed.");
        return 1;
    }
    const dev_config_t cfg = gEnv.pDeviceConfig->config;
    auto timerMs = [&](int timer, int otherwise) {
        switch (timer) {
        case BUTTON_TIMER_1: return int(cfg.button_timer1_ms);
        case BUTTON_TIMER_2: return int(cfg.button_timer2_ms);
        case BUTTON_TIMER_3: return int(cfg.button_timer3_ms);
        default: return otherwise;
        }
    };
    const int MARGIN = 60;   // USB report period, a firmware pass and the PC's timing
    int a2b[HSR_MAX_AXES];
    for (int a = 0; a < HSR_MAX_AXES; ++a) a2b[a] = cfg.axes_to_buttons[a].buttons_cnt;
    auto inName = [&](int phys) {
        QString n = HsrBoard::physicalInputName(phys, cfg.pins, a2b);
        return n.isEmpty() ? QStringLiteral("input %1").arg(phys) : n;
    };

    // inputs that some shifted button uses: their buttons depend on the shift layer
    bool shiftedInput[HSR_MAX_PHYS] = {};
    for (int i = 0; i < HSR_MAX_BUTTONS; ++i) {
        const button_t &b = cfg.buttons[i];
        if (b.physical_num >= 0 && b.physical_num < HSR_MAX_PHYS && b.shift_modificator) shiftedInput[b.physical_num] = true;
    }

    struct Btn {
        int num, phys, type;
        bool inv;
        int delay, press;       // ms
        QString kind;
        int inputChanges = 0, buttonChanges = 0, pulses = 0, triggers = 0, problems = 0;
        int badRun = 0, blips = 0;  // packets in a row that disagree; disagreements of one packet
        qint64 settleAt = 0;    // the button must match its input from this time on
        qint64 pulseDue = -1;   // a toggle switch's pulse must have started by then
        int last = -1;
    };
    QVector<Btn> btns;
    QStringList notChecked;
    for (int i = 0; i < HSR_MAX_BUTTONS; ++i) {
        const button_t &b = cfg.buttons[i];
        if (b.physical_num < 0 || b.physical_num >= HSR_MAX_PHYS || b.is_disabled) continue;
        QString name;
        switch (b.type) {
        case BUTTON_NORMAL: name = "Button normal"; break;
        case SWITCH_CENTER: name = "Switch center"; break;
        case TOGGLE_SWITCH: name = "Toggle switch ON/OFF"; break;
        case TOGGLE_SWITCH_ON: name = "Toggle switch ON"; break;
        case TOGGLE_SWITCH_OFF: name = "Toggle switch OFF"; break;
        default: break;
        }
        QString what = QStringLiteral("button %1 (%2)").arg(i + 1).arg(inName(b.physical_num));
        if (name.isEmpty()) { notChecked << what + QStringLiteral(": function %1").arg(b.type); continue; }
        if (b.shift_modificator || shiftedInput[b.physical_num]) { notChecked << what + ": works with shifts"; continue; }
        Btn x;
        x.num = i;
        x.phys = b.physical_num;
        x.type = b.type;
        x.inv = b.is_inverted;
        x.delay = timerMs(b.delay_timer, 0);
        int press = timerMs(b.press_timer, 100);
        x.press = press == 0 ? 100 : press;
        x.kind = name;
        btns << x;
    }
    if (btns.isEmpty()) {
        out("No logical buttons with a switch or normal function to check.");
        return 1;
    }

    auto bit = [](const uint8_t *data, int i) { return (data[i / 8] >> (i % 8)) & 1; };
    QElapsedTimer clock;
    clock.start();
    params_report_t prev{};
    bool havePrev = false;
    int packets = 0;
    QStringList problems;
    auto problem = [&](Btn &x, const QString &text) {
        x.problems++;
        if (x.problems <= 5) {
            QString line = QStringLiteral("%1 s  button %2 (%3, %4): %5")
                               .arg(clock.elapsed() / 1000.0, 6, 'f', 2).arg(x.num + 1)
                               .arg(inName(x.phys)).arg(x.kind).arg(text);
            problems << line;
            out("  PROBLEM " + line);
        }
    };

    QMetaObject::Connection watch = s.onParams([&] {
        const params_report_t p = gEnv.pDeviceConfig->paramsReport;
        const qint64 now = clock.elapsed();
        packets++;
        for (Btn &x : btns) {
            int in = bit(p.phy_button_data, x.phys);
            int next = x.phys + 1 < HSR_MAX_PHYS ? bit(p.phy_button_data, x.phys + 1) : 0;
            int state = bit(p.log_button_data, x.num) ^ x.inv;     // before the button's inversion
            int inWas = havePrev ? bit(prev.phy_button_data, x.phys) : in;
            int nextWas = havePrev && x.phys + 1 < HSR_MAX_PHYS ? bit(prev.phy_button_data, x.phys + 1) : next;
            bool rose = x.last == 0 && state == 1;
            if (x.last >= 0 && state != x.last) x.buttonChanges++;
            x.last = state;
            if (havePrev == false) {
                x.settleAt = now + x.delay + x.press + MARGIN;
                continue;
            }

            if (x.type == BUTTON_NORMAL || x.type == SWITCH_CENTER) {
                bool changed = in != inWas || (x.type == SWITCH_CENTER && next != nextWas);
                if (changed) {
                    x.inputChanges++;
                    x.settleAt = now + x.delay + x.press + MARGIN;
                }
                // The live data's inputs (part 0) and logical buttons (part 1) are
                // read in two requests, a few ms apart: a flip between them shows
                // in one packet only. Two packets in a row is a real disagreement.
                int want = x.type == SWITCH_CENTER ? (!in && !next) : in;
                if (now >= x.settleAt && state != want) {
                    if (++x.badRun == 2) {
                        problem(x, QStringLiteral("is %1 but should be %2").arg(state ? "on" : "off").arg(want ? "on" : "off"));
                    }
                } else {
                    if (x.badRun == 1) x.blips++;
                    x.badRun = 0;
                }
                continue;
            }

            // toggle switch types
            if (in != inWas) x.inputChanges++;
            bool trigger = x.type == TOGGLE_SWITCH ? in != inWas : x.type == TOGGLE_SWITCH_ON ? in > inWas : in < inWas;
            if (rose) {
                x.pulses++;
                if (x.pulseDue < 0 && now >= x.settleAt) problem(x, "pulsed with no flip in its direction");
                x.pulseDue = -1;
            }
            if (trigger) {
                x.triggers++;
                // a flip during a pulse that's still on runs into it, as in the firmware
                if (state == 0 && x.pulseDue < 0) x.pulseDue = now + x.delay + MARGIN;
                x.settleAt = now + x.delay + x.press + MARGIN;
            }
            if (x.pulseDue >= 0 && now > x.pulseDue && state == 0) {
                problem(x, "gave no pulse for a flip");
                x.pulseDue = -1;
            }
            if (now >= x.settleAt && state != 0) {
                problem(x, "stays on after its pulse");
                x.settleAt = now + 1000;
            }
        }
        prev = p;
        havePrev = true;
    });

    out(QStringLiteral("Watching %1 logical buttons for %2 s: flip every switch and press every button.")
            .arg(btns.size()).arg(seconds));
    waitUntil([] { return false; }, seconds * 1000);
    QObject::disconnect(watch);

    out(QStringLiteral("\n%1 live data packets in %2 s").arg(packets).arg(seconds));
    QStringList idle;
    for (const Btn &x : btns) {
        QString line = QStringLiteral("  button %1  %2  %3").arg(x.num + 1, 2).arg(inName(x.phys), -5).arg(x.kind, -20);
        if (x.inputChanges == 0) {
            idle << QStringLiteral("%1").arg(x.num + 1);
            line += "  input never changed: not tested";
        } else if (x.type == BUTTON_NORMAL || x.type == SWITCH_CENTER) {
            line += QStringLiteral("  input changed %1x, button changed %2x").arg(x.inputChanges).arg(x.buttonChanges);
            if (x.blips) line += QStringLiteral(", %1 one-packet blip(s)").arg(x.blips);
        } else {
            line += QStringLiteral("  %1 flips in its direction, %2 pulses").arg(x.triggers).arg(x.pulses);
        }
        line += x.problems ? QStringLiteral("  %1 PROBLEM(S)").arg(x.problems) : (x.inputChanges ? "  OK" : "");
        out(line);
    }
    for (const QString &n : notChecked) out("  not checked: " + n);
    out(problems.isEmpty() ? "No problems." : QStringLiteral("%1 problem(s).").arg(problems.size()));
    if (idle.isEmpty() == false) out("Not tested (their input never changed): buttons " + idle.join(", "));
    return problems.isEmpty() ? 0 : 1;
}

void printInfo(const QStringList &names)
{
    const hsr_info_t &i = gEnv.pDeviceConfig->info;
    out("Devices:       " + names.join(", "));
    out("Firmware:      " + versionText(i.firmware_version) + QStringLiteral(", %1 MHz").arg(i.cpu_mhz)
        + (i.usb_serial_port ? ", with USB serial port" : ""));
    out(QStringLiteral("Protocol:      %1, board 0x%2 (%3), settings v%4 (%5 bytes)")
            .arg(i.protocol_version).arg(i.board_id, 2, 16, QChar('0')).arg(HsrBoard::boardName(i.board_id))
            .arg(i.config_version).arg(i.config_size));
    out(QStringLiteral("Board ID:      %1, settings from %2")
            .arg(i.unique_id, 8, 16, QChar('0')).arg(i.config_from_eeprom ? "EEPROM" : "factory defaults"));
    out(QStringLiteral("Health:        %1 B stack never used, longest pass %2 us, %3 commands, %4 replies dropped")
            .arg(i.stack_free).arg(i.pass_max_us).arg(i.commands).arg(i.replies_dropped));
}

// --board 4.0: the user says the Pro Micro is on a HeliSR Rev 4.0 board (0 = not said, -1 = not that board)
int statedBoard(const QString &text)
{
    if (text.isEmpty()) return 0;
    if (text == "4.0" || text == "4") return HSR_BOARD_ID;
    return -1;
}

int flash(const QString &hex, Session *session, const QString &port, int stated)
{
    if (QFileInfo::exists(hex) == false) {
        out("No such file: " + hex);
        return 2;
    }
    // which board the file is for, against the board the Pro Micro is on
    FirmwareFile::Info file = FirmwareFile::read(hex);
    out(QFileInfo(hex).fileName() + ": " + FirmwareFile::describe(file));
    int deviceBoard = session ? gEnv.pDeviceConfig->info.board_id : 0;
    FirmwareFile::Check check = FirmwareFile::check(file, deviceBoard, stated);
    if (check.verdict != FirmwareFile::Ok) {
        out("Not flashed. " + check.message);
        if (check.verdict == FirmwareFile::Confirm) {
            out("If you're sure it's on a HeliSR Rev 4.0 board (or on no board), say so: --board 4.0");
        }
        return 1;
    }
    AvrFlasher avr;
    bool done = false, ok = false;
    int lastPercent = -10;
    QObject::connect(&avr, &AvrFlasher::status, [](const QString &s) { out(s); });
    QObject::connect(&avr, &AvrFlasher::progress, [&](int p) {
        if ((p >= lastPercent + 10 || p == 100) && p != lastPercent) {
            out(QStringLiteral("  %1 %").arg(p));
            lastPercent = p;
        }
    });
    QObject::connect(&avr, &AvrFlasher::finished, [&](bool success, const QString &message) {
        ok = success;
        done = true;
        out(message);
    });
    avr.prepare();
    if (session) {
        out("Restarting the device into its bootloader...");
        if (session->bootloader() == false) {
            out("The device didn't answer the bootloader command.");
            return 1;
        }
        avr.flashWhenBootloaderAppears(hex, 10000);
    } else if (port.isEmpty() == false) {
        out("1200-baud touch on " + port);
        if (AvrFlasher::touch1200(port) == false) {
            out(port + " couldn't be opened.");
            return 1;
        }
        avr.flashWhenBootloaderAppears(hex, 10000);
    } else {
        out("Double-tap RST on the Pro Micro now...");
        avr.flashWhenBootloaderAppears(hex, 20000);
    }
    waitUntil([&] { return done; }, 120000);
    return ok ? 0 : 1;
}

int roundtrip(Session &s)
{
    // 1. read the current settings
    if (s.read() == false) { out("FAIL: read"); return 1; }
    dev_config_t original = gEnv.pDeviceConfig->config;
    out("Read the settings.");

    // 2. write changed settings (most fields touched), read them back
    dev_config_t test = original;
    strncpy(test.device_name, "HSR Roundtrip Test", HSR_NAME_LEN);
    test.button_debounce_ms = 17;
    test.buttons[20].physical_num = 3;
    test.buttons[20].type = SWITCH_CENTER;
    test.axis_config[5].source_main = 2;
    test.axis_config[5].out_enabled = 1;
    test.axes_to_buttons[0].buttons_cnt = 3;
    test.led_pwm_config[2].duty_cycle = 77;
    test.encoders[7] = ENCODER_CONF_4x;
    gEnv.pDeviceConfig->config = test;
    if (s.write() == false) { out("FAIL: write"); return 1; }
    out("Wrote test settings; the device restarted.");
    if (s.read() == false) { out("FAIL: read back"); return 1; }
    bool same = memcmp(&test, &gEnv.pDeviceConfig->config, sizeof(test)) == 0;
    out(same ? "Read back identical: OK" : "FAIL: read back differs");
    printInfo(s.names());

    // 3. put the original back
    gEnv.pDeviceConfig->config = original;
    if (s.write() == false) { out("FAIL: restoring the original settings"); return 1; }
    if (s.read() == false) { out("FAIL: read after restore"); return 1; }
    bool restored = memcmp(&original, &gEnv.pDeviceConfig->config, sizeof(original)) == 0;
    out(restored ? "Original settings restored: OK" : "FAIL: restored settings differ");
    return same && restored ? 0 : 1;
}

QString sensorLine(const hsr_sensor_status_t &s)
{
    static const char *const names[] = {"starting", "OK", "no magnet", "magnet weak", "magnet strong", "no sensor",
                                        "no switch", "bus error"};
    QString line = QStringLiteral("%1 kHz, %2 bus resets |").arg(s.i2c_khz).arg(s.bus_resets);
    for (int i = 0; i < HSR_AX_INPUTS; ++i) {
        const hsr_sensor_port_t &p = s.port[i];
        line += QStringLiteral(" AX%1 %2%3 raw %4 out %5 agc %6 err %7 |").arg(i + 1)
                    .arg(p.state < 8 ? names[p.state] : "?").arg((p.flags & HSR_SENSOR_RANGE_OK) ? " (range)" : "")
                    .arg(p.raw_angle).arg(p.angle).arg(p.agc).arg(p.errors);
    }
    return line;
}

QString sensorConfigLine(const hsr_sensor_config_t &c)
{
    QString line = QStringLiteral("v%1, %2 kHz |").arg(c.version).arg(c.i2c_khz);
    for (int i = 0; i < HSR_AX_INPUTS; ++i) {
        line += QStringLiteral(" AX%1 %2-%3").arg(i + 1).arg(c.range[i].zpos).arg(c.range[i].mpos);
    }
    return line;
}

// Rev 4.0: the AS5600 settings saved, read back, kept through a restart,
// refused when out of range, and the originals put back. Works without sensors: the board keeps the
// settings whether or not anything answers on its ports.
int sensorRoundtrip(Session &s)
{
    if (s.readSensors() == false) { out("FAIL: reading the AS5600 settings"); return 1; }
    hsr_sensor_config_t original = gEnv.pDeviceConfig->sensorConfig;
    out("Read:      " + sensorConfigLine(original));

    hsr_sensor_config_t test = original;
    test.i2c_khz = original.i2c_khz == 50 ? 25 : 50;
    test.range[0] = {1000, 3000};
    test.range[2] = {3900, 200};        // across 0
    test.range[3] = {0, 0};
    if (s.writeSensors(test) == false) { out("FAIL: writing test settings"); return 1; }
    if (s.readSensors() == false) { out("FAIL: read back"); return 1; }
    bool same = memcmp(&test, &gEnv.pDeviceConfig->sensorConfig, sizeof(test)) == 0;
    out("Wrote:     " + sensorConfigLine(test));
    out(same ? "Read back identical: OK" : "FAIL: read back " + sensorConfigLine(gEnv.pDeviceConfig->sensorConfig));
    bool clock = s.sensorStatus(3, 2000) && gEnv.pDeviceConfig->sensorStatus.i2c_khz == test.i2c_khz;
    out(clock ? "The status reports the new clock: OK" : "FAIL: the status doesn't report the new clock");
    out("Status:    " + sensorLine(gEnv.pDeviceConfig->sensorStatus));

    // kept through a restart: write the main settings back unchanged, which restarts the board
    bool survived = s.read() && s.write() && s.readSensors()
                    && memcmp(&test, &gEnv.pDeviceConfig->sensorConfig, sizeof(test)) == 0;
    out(survived ? "Kept through a restart: OK" : "FAIL: not kept through a restart " + sensorConfigLine(gEnv.pDeviceConfig->sensorConfig));

    // out of range: refused, and nothing changes
    hsr_sensor_config_t bad = test;
    bad.range[1] = {100, 150};          // under 18 degrees
    bool refused = s.writeSensors(bad) == false;
    bad = test;
    bad.i2c_khz = 40;
    refused = refused && s.writeSensors(bad) == false;
    bool kept = s.readSensors() && memcmp(&test, &gEnv.pDeviceConfig->sensorConfig, sizeof(test)) == 0;
    out(refused && kept ? "Out-of-range settings refused, nothing changed: OK" : "FAIL: out-of-range settings");

    if (s.writeSensors(original) == false || s.readSensors() == false) { out("FAIL: restoring"); return 1; }
    bool restored = memcmp(&original, &gEnv.pDeviceConfig->sensorConfig, sizeof(original)) == 0;
    out(restored ? "Original settings restored: OK" : "FAIL: restored settings differ");
    return same && clock && survived && refused && kept && restored ? 0 : 1;
}
}

bool Cli::isCliCommand(const QStringList &args)
{
    for (const QString &a : args) {
        if (COMMANDS.contains(a)) return true;
    }
    return false;
}

int Cli::run(const QStringList &args)
{
    attachConsole();
    auto value = [&](const QString &opt) {
        int i = args.indexOf(opt);
        return (i >= 0 && i + 1 < args.size()) ? args[i + 1] : QString();
    };
    int deviceIndex = qMax(1, value("--device").toInt()) - 1;

    if (args.contains("--help")) {
        out("HeliSR Configurator " APP_VERSION);
        out("  --info | --read <file.cfg> | --write <file.cfg> | --write-defaults | --params [s]");
        out("  --flash <file.hex> | --flash-new <file.hex> [--port COMx] [--board 4.0] | --roundtrip   [--device <n>]");
        out("  --sensors [s] | --sensor-roundtrip | --sensor-debug [1-4] [--clear]");
        out("  --logic [s]   watch the logical buttons against their inputs while you flip the switches");
        out("  --save-defaults <file.cfg> | --hex-info <file.hex>   (no device needed)");
        out("--flash checks which board the file is for, and refuses firmware for another board. --board 4.0 says");
        out("the Pro Micro is on a HeliSR Rev 4.0 board, when the file doesn't say or the device's firmware says another.");
        return 0;
    }
    int stated = statedBoard(value("--board"));
    if (stated < 0) {
        out("--board takes 4.0 (HeliSR Rev 4.0 is the only board)");
        return 2;
    }
    if (args.contains("--hex-info")) {
        FirmwareFile::Info file = FirmwareFile::read(value("--hex-info"));
        out(value("--hex-info") + ": " + FirmwareFile::describe(file));
        if (file.readable) out(QStringLiteral("%1 bytes of program").arg(file.bytes));
        return file.readable ? 0 : 1;
    }
    if (args.contains("--save-defaults")) {
        QString file = value("--save-defaults");
        if (file.isEmpty()) {
            out("--save-defaults needs a file name");
            return 2;
        }
        dev_config_t cfg;
        hsr_config_defaults(&cfg);
        ConfigToFile::saveDeviceConfigToFile(QFileInfo(file).absoluteFilePath(), cfg);
        out("Saved the factory settings to " + file);
        return 0;
    }
    if (args.contains("--flash-new")) {
        return flash(value("--flash-new"), nullptr, value("--port"), stated);
    }

    Session s(deviceIndex);
    if (s.connect() == false) {
        return 1;
    }
    if (args.contains("--flash")) {
        return flash(value("--flash"), &s, QString(), stated);
    }
    if (s.compatible() == false) {
        return 1;
    }

    if (args.contains("--info")) {
        printInfo(s.names());
        return 0;
    }
    if (args.contains("--read")) {
        QString file = value("--read");
        if (s.read() == false) { out("Reading the settings failed."); return 1; }
        ConfigToFile::saveDeviceConfigToFile(QFileInfo(file).absoluteFilePath(), gEnv.pDeviceConfig->config);
        out("Saved the settings to " + file);
        return 0;
    }
    if (args.contains("--write") || args.contains("--write-defaults")) {
        dev_config_t cfg;
        hsr_config_defaults(&cfg);
        if (args.contains("--write")) {
            QString file = value("--write");
            if (ConfigToFile::loadDeviceConfigFromFile(nullptr, file, cfg) == false) {
                out("Couldn't load " + file);
                return 1;
            }
        }
        gEnv.pDeviceConfig->config = cfg;
        if (s.write() == false) { out("Writing the settings failed."); return 1; }
        out("Settings written; the device restarted with them.");
        return 0;
    }
    if (args.contains("--params")) {
        int seconds = qMax(1, value("--params").toInt());
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < seconds * 1000) {
            waitUntil([] { return false; }, 250);
            const params_report_t &p = gEnv.pDeviceConfig->paramsReport;
            QString line = QStringLiteral("%1 ms  AX:").arg(t.elapsed(), 5);
            // the board's analog sources: AX1-AX4, the spare analog pins, A2 and A3
            for (int i = 0; i < HSR_ANALOG_SOURCES; ++i) {
                line += QStringLiteral(" %1").arg(hsr_params_analog(&p, uint8_t(i)), 4);
            }
            line += "  inputs:";
            for (int i = HSR_MAX_PHYS / 8 - 1; i >= 0; --i) {
                line += QStringLiteral(" %1").arg(p.phy_button_data[i], 2, 16, QChar('0'));
            }
            line += "  axes:";
            for (int i = 0; i < 4; ++i) {
                line += QStringLiteral(" %1").arg(p.axis_data[i], 6);
            }
            out(line);
        }
        out(QStringLiteral("%1 live data packets in %2 s").arg(s.paramsCount()).arg(seconds));
        return 0;
    }
    if (args.contains("--roundtrip")) {
        return roundtrip(s);
    }
    if (args.contains("--logic")) {
        return logicCheck(s, qMax(5, value("--logic").toInt()));
    }
    if (args.contains("--sensors") || args.contains("--sensor-roundtrip") || args.contains("--sensor-debug")) {
        if (gEnv.pDeviceConfig->info.board_id != HSR_BOARD_ID) {
            out("The device isn't a HeliSR Rev 4.0 board: it has no I2C sensors.");
            return 1;
        }
        if (args.contains("--sensor-roundtrip")) {
            return sensorRoundtrip(s);
        }
        if (args.contains("--sensor-debug")) {
            // every port, or the one given (1-4)
            int only = value("--sensor-debug").toInt();
            if (value("--sensor-debug").startsWith("--") == false && value("--sensor-debug").isEmpty() == false
                && (only < 1 || only > HSR_AX_INPUTS)) {
                out("--sensor-debug takes a port, 1-4");
                return 2;
            }
            bool haveConfig = s.readSensors();
            int failed = 0;
            for (int n = 0; n < HSR_AX_INPUTS; ++n) {
                if (only && n != only - 1) continue;
                if (s.sensorDebug(n, args.contains("--clear")) == false) {
                    out(QStringLiteral("AX%1: no answer to SENSOR_DEBUG (firmware older than this app?)").arg(n + 1));
                    failed++;
                    continue;
                }
                const hsr_sensor_debug_t &d = gEnv.pDeviceConfig->sensorDebug;
                const hsr_sensor_range_t *saved = haveConfig ? &gEnv.pDeviceConfig->sensorConfig.range[n] : nullptr;
                // the console's code page may have no ² or °
                auto plain = [](QString s) { return s.replace(QChar(0x00B2), '2').replace(QChar(0x00B0), " deg"); };
                for (const QString &line : As5600I2cHelper::debugLines(d, saved)) out(plain(line));
                for (const QString &hint : As5600I2cHelper::debugHints(d)) out("Hint: " + plain(hint));
                if (args.contains("--clear")) out("Counters cleared.");
                out(QString());
            }
            return failed ? 1 : 0;
        }
        if (s.readSensors()) out("Settings: " + sensorConfigLine(gEnv.pDeviceConfig->sensorConfig));
        int seconds = qMax(1, value("--sensors").toInt());
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < seconds * 1000) {
            if (s.sensorStatus(5, 2000) == false) { out("FAIL: no status"); return 1; }
            out(QStringLiteral("%1 ms  ").arg(t.elapsed(), 5) + sensorLine(gEnv.pDeviceConfig->sensorStatus));
        }
        return 0;
    }
    return 0;
}
