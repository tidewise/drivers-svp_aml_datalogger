#include <base/Pressure.hpp>
#include <base/Temperature.hpp>
#include <base/Time.hpp>
#include <gtest/gtest.h>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <svp_aml_datalogger/Driver.hpp>
#include <sys/socket.h>
#include <unistd.h>

using namespace svp_aml_datalogger;

class TestDriver : public Driver {
public:
    using Driver::extractPacket;
};

std::string withChecksum(std::string const& payload)
{
    uint8_t checksum = 0;
    for (char c : payload) {
        checksum ^= static_cast<uint8_t>(c);
    }
    std::ostringstream ss;
    ss << payload << "*" << std::hex << std::uppercase << std::setw(2)
       << std::setfill('0') << static_cast<int>(checksum);
    return ss.str();
}

TEST(DriverTest, it_parses_a_valid_measurement_line)
{
    std::string line = "2026-09-16,11:26:01.10,8.11,0.25346,1499.773,0.25183*0B";
    Measurements m = Driver::parseMeasurementLine(line,
        {MEASURE_DATE,
            MEASURE_TIME,
            MEASURE_BATTERY_VOLTAGE,
            MEASURE_PRESSURE,
            MEASURE_SOUND_VELOCITY,
            MEASURE_DEPTH});

    base::Time expected_time = base::Time::fromTimeValues(2026, 9, 16, 11, 26, 1, 100, 0);
    ASSERT_EQ(m.time, expected_time);
    ASSERT_NEAR(8.11, m.battery_voltage, 1e-5);
    ASSERT_NEAR(0.025346, m.pressure.toBar(), 1e-5);
    ASSERT_NEAR(1499.773, m.sound_velocity, 1e-3);
    ASSERT_NEAR(0.25183, m.depth, 1e-5);
}

TEST(DriverTest, it_parses_a_valid_measurement_line_with_extra_spaces_and_newlines)
{
    std::string line =
        "  2026-09-16, 11:26:01.10 , 8.11 , 0.25346 , 1499.773 , 0.25183 *0B\r\n";
    Measurements m = Driver::parseMeasurementLine(line,
        {MEASURE_DATE,
            MEASURE_TIME,
            MEASURE_BATTERY_VOLTAGE,
            MEASURE_PRESSURE,
            MEASURE_SOUND_VELOCITY,
            MEASURE_DEPTH});

    base::Time expected_time = base::Time::fromTimeValues(2026, 9, 16, 11, 26, 1, 100, 0);
    ASSERT_EQ(expected_time, m.time);
    ASSERT_NEAR(8.11, m.battery_voltage, 1e-5);
    ASSERT_NEAR(0.025346, m.pressure.toBar(), 1e-5);
    ASSERT_NEAR(1499.773, m.sound_velocity, 1e-3);
    ASSERT_NEAR(0.25183, m.depth, 1e-5);
}

TEST(DriverTest, it_throws_on_missing_checksum)
{
    std::string line = "2026-09-16,11:26:01.10,8.11,0.25346,1499.773,0.25183";
    ASSERT_THROW(Driver::parseMeasurementLine(line,
                     {MEASURE_DATE,
                         MEASURE_TIME,
                         MEASURE_BATTERY_VOLTAGE,
                         MEASURE_PRESSURE,
                         MEASURE_SOUND_VELOCITY,
                         MEASURE_DEPTH}),
        ChecksumError);
}

TEST(DriverTest, it_throws_on_invalid_checksum)
{
    std::string line = "2026-09-16,11:26:01.10,8.11,0.25346,1499.773,0.25183*AA";
    ASSERT_THROW(Driver::parseMeasurementLine(line,
                     {MEASURE_DATE,
                         MEASURE_TIME,
                         MEASURE_BATTERY_VOLTAGE,
                         MEASURE_PRESSURE,
                         MEASURE_SOUND_VELOCITY,
                         MEASURE_DEPTH}),
        ChecksumError);
}

TEST(DriverTest, it_throws_on_malformed_checksum)
{
    std::string line = "2026-09-16,11:26:01.10,8.11,0.25346,1499.773,0.25183*";
    ASSERT_THROW(Driver::parseMeasurementLine(line,
                     {MEASURE_DATE,
                         MEASURE_TIME,
                         MEASURE_BATTERY_VOLTAGE,
                         MEASURE_PRESSURE,
                         MEASURE_SOUND_VELOCITY,
                         MEASURE_DEPTH}),
        ChecksumError);
}

TEST(DriverTest, it_throws_on_empty_or_invalid_lines)
{
    // Empty line
    ASSERT_THROW(Driver::parseMeasurementLine("", {MEASURE_DATE}), std::runtime_error);
    // Too few fields
    ASSERT_THROW(
        Driver::parseMeasurementLine("2026-09-16,11:26:01.10,8.11",
            {MEASURE_DATE, MEASURE_TIME, MEASURE_BATTERY_VOLTAGE, MEASURE_PRESSURE}),
        std::runtime_error);
    // Invalid date format
    ASSERT_THROW(Driver::parseMeasurementLine(
                     "2026/09/16,11:26:01.10,8.11,0.25346,1499.773,0.25183",
                     {MEASURE_DATE,
                         MEASURE_TIME,
                         MEASURE_BATTERY_VOLTAGE,
                         MEASURE_PRESSURE,
                         MEASURE_SOUND_VELOCITY,
                         MEASURE_DEPTH}),
        std::runtime_error);
    // Invalid time format
    ASSERT_THROW(Driver::parseMeasurementLine(
                     "2026-09-16,11-26-01.10,8.11,0.25346,1499.773,0.25183",
                     {MEASURE_DATE,
                         MEASURE_TIME,
                         MEASURE_BATTERY_VOLTAGE,
                         MEASURE_PRESSURE,
                         MEASURE_SOUND_VELOCITY,
                         MEASURE_DEPTH}),
        std::runtime_error);
    // Non-numeric fields
    ASSERT_THROW(Driver::parseMeasurementLine(
                     "2026-09-16,11:26:01.10,abc,0.25346,1499.773,0.25183",
                     {MEASURE_DATE,
                         MEASURE_TIME,
                         MEASURE_BATTERY_VOLTAGE,
                         MEASURE_PRESSURE,
                         MEASURE_SOUND_VELOCITY,
                         MEASURE_DEPTH}),
        std::runtime_error);
}

TEST(DriverTest, it_extracts_packets_correctly)
{
    TestDriver driver;

    // Buffer without a newline
    std::string data1 = "partial data";
    int res1 = driver.extractPacket(reinterpret_cast<uint8_t const*>(data1.c_str()),
        data1.size());
    ASSERT_EQ(0, res1);

    // Buffer with a newline
    std::string data2 = "line 1\nline 2\n";
    int res2 = driver.extractPacket(reinterpret_cast<uint8_t const*>(data2.c_str()),
        data2.size());
    ASSERT_EQ(7, res2); // "line 1\n" is 7 bytes

    // Buffer exceeding max packet size with no newline
    std::string data3(Driver::MAX_PACKET_SIZE, 'a');
    int res3 = driver.extractPacket(reinterpret_cast<uint8_t const*>(data3.c_str()),
        data3.size());
    ASSERT_EQ(-1, res3);
}

class TestDriverStartMeasuring : public ::testing::Test {
protected:
    int fds[2];
    Driver* driver;

    void SetUp() override
    {
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) < 0) {
            throw std::runtime_error("socketpair failed");
        }
    }

    void TearDown() override
    {
        delete driver;
        close(fds[1]); // fds[0] is closed by driver destructor
    }

    void initDriver(Configuration const& config)
    {
        driver = new Driver(config);
        driver->setFileDescriptor(fds[0], true);
        // Set small timeouts for fast tests
        driver->setReadTimeout(base::Time::fromMilliseconds(100));
        driver->setWriteTimeout(base::Time::fromMilliseconds(100));
    }

    void writeMockData(std::string const& data)
    {
        ssize_t bytes_written = write(fds[1], data.c_str(), data.size());
        (void)bytes_written;
    }

    std::string readWrittenCommand()
    {
        char buf[256];
        ssize_t bytes_read = read(fds[1], buf, sizeof(buf) - 1);
        if (bytes_read > 0) {
            buf[bytes_read] = '\0';
            return std::string(buf);
        }
        return "";
    }
};

TEST_F(TestDriverStartMeasuring, it_starts_measuring_and_enforces_correct_configuration)
{
    Configuration config;
    config.configurable_parameters =
        DATE | TIME | BATTERY_VOLTAGE | DEPTH | CALCULATED_SOUND_VELOCITY;
    initDriver(config);

    // Two prompts needed at the end, one for the return of display sensors, and other
    // for the return of monitor
    writeMockData("[MeasurementMetadata]\n"
                  "Columns=Date,Time,Vbat,Pressure,CalcSV,Depth\n"
                  "Units=yyyy-mm-dd,hh:mm:ss.ss,V,dBar,m/s,m\n"
                  "[MeasurementData]\n>\n>");
    auto metadata = driver->displaySensorsParsed();
    ASSERT_NO_THROW(driver->startMeasuring(metadata));
    ASSERT_EQ(readWrittenCommand(), "display sensors\rmonitor\r");
}

TEST_F(TestDriverStartMeasuring,
    it_supports_arbitrary_column_orders_for_enforcement_and_parsing)
{
    Configuration config;
    config.configurable_parameters =
        DATE | TIME | BATTERY_VOLTAGE | DEPTH | CALCULATED_SOUND_VELOCITY;
    initDriver(config);

    // Two prompts needed at the end, one for the return of display sensors, and other
    // for the return of monitor
    writeMockData("[MeasurementMetadata]\n"
                  "Columns=Time,Date,CalcSV,Depth,Vbat,Pressure\n"
                  "Units=hh:mm:ss.ss,yyyy-mm-dd,m/s,m,V,dBar\n"
                  "[MeasurementData]\n>\n>");
    auto metadata = driver->displaySensorsParsed();
    ASSERT_NO_THROW(driver->startMeasuring(metadata));
    ASSERT_EQ(readWrittenCommand(), "display sensors\rmonitor\r");

    // Feed a line corresponding to the custom column order
    // Time,Date,SV,Depth,Vbat,Pressure
    writeMockData("11:26:01.10,2026-09-16,1499.773,0.25183,8.11,0.25346*0B\n");

    auto m = driver->readMeasurements();
    ASSERT_TRUE(m.has_value());

    base::Time expected_time = base::Time::fromTimeValues(2026, 9, 16, 11, 26, 1, 100, 0);
    ASSERT_EQ(expected_time, m->time);
    ASSERT_NEAR(8.11, m->battery_voltage, 1e-5);
    ASSERT_NEAR(0.025346, m->pressure.toBar(), 1e-5);
    ASSERT_NEAR(1499.773, m->calc_sound_velocity, 1e-3);
    ASSERT_NEAR(0.25183, m->depth, 1e-5);
}

TEST_F(TestDriverStartMeasuring, it_throws_if_a_configured_parameter_is_missing)
{
    Configuration config;
    config.configurable_parameters =
        DATE | TIME | BATTERY_VOLTAGE | DEPTH | CALCULATED_SOUND_VELOCITY;
    initDriver(config);

    writeMockData("[MeasurementMetadata]\n"
                  "Columns=Date,Time,Pressure,SV,Depth\n" // Missing Vbat
                  "Units=yyyy-mm-dd,hh:mm:ss.ss,dBar,m/s,m\n"
                  "[MeasurementData]\n>\n");

    auto metadata = driver->displaySensorsParsed();
    ASSERT_THROW(driver->startMeasuring(metadata), std::runtime_error);
}

TEST_F(TestDriverStartMeasuring, it_throws_if_an_unconfigured_parameter_is_present)
{
    Configuration config;
    config.configurable_parameters =
        DATE | TIME | DEPTH | CALCULATED_SOUND_VELOCITY; // No BATTERY_VOLTAGE
    initDriver(config);

    writeMockData("[MeasurementMetadata]\n"
                  "Columns=Date,Time,Vbat,Pressure,SV,Depth\n" // Vbat is present
                  "Units=yyyy-mm-dd,hh:mm:ss.ss,V,dBar,m/s,m\n"
                  "[MeasurementData]\n>\n");

    auto metadata = driver->displaySensorsParsed();
    ASSERT_THROW(driver->startMeasuring(metadata), std::runtime_error);
}

TEST_F(TestDriverStartMeasuring, it_throws_on_metadata_timeout)
{
    Configuration config;
    initDriver(config);

    writeMockData(
        "[MeasurementMetadata]\nColumns=Date,Time\n"); // No [MeasurementData] to end the
    // metadata block

    ASSERT_THROW(driver->displaySensorsParsed(), std::runtime_error);
}

std::string mockDisplayOptions(Configuration const& config)
{
    std::string out = "[Header]\n";
    out +=
        "ScanMode=" + std::string(config.sampling_mode == SINGLE ? "Single" : "Burst") +
        "\n";

    std::string trigger_str = "Time";
    if (config.sampling_trigger.mode == BY_SOUND_VELOCITY_INCREMENT)
        trigger_str = "SV Inc";
    else if (config.sampling_trigger.mode == BY_PRESSURE_INCREMENT)
        trigger_str = "P Inc";
    out += "ScanTrigger=" + trigger_str + "\n";

    if (config.sampling_trigger.samples_per_s >= 1.0f) {
        out += "SensorSampleRate=" +
               std::to_string(
                   static_cast<int>(round(config.sampling_trigger.samples_per_s))) +
               "\n";
        out += "SensorSampleRateUnits=/sec\n";
    }
    else {
        out += "SensorSampleRate=" +
               std::to_string(static_cast<int>(
                   round(1.0f / config.sampling_trigger.samples_per_s))) +
               "\n";
        out += "SensorSampleRateUnits=seconds\n";
    }

    out +=
        "SoundInc=" + std::to_string(config.sampling_trigger.sound_velocity_increment) +
        "\n";
    out += "PressureInc=" +
           std::to_string(config.sampling_trigger.pressure_increment.toBar() * 10) + "\n";
    out += "BurstIntervalSecs=" +
           std::to_string(config.burst_parameters.burst_interval.toSeconds()) + "\n";
    out += "BurstSamples=" + std::to_string(config.burst_parameters.samples_per_burst) +
           "\n";
    out +=
        "BurstMonitor=" +
        std::string(config.burst_parameters.monitor == SAMPLES ? "Samples" : "Average") +
        "\n";

    auto add_bool = [&](std::string const& key, bool val) {
        out += key + "=" + (val ? "yes" : "no") + "\n";
    };

    add_bool("DisplayDate", (config.configurable_parameters & DATE) != 0);
    add_bool("DisplayTime", (config.configurable_parameters & TIME) != 0);
    add_bool("DisplayVbat", (config.configurable_parameters & BATTERY_VOLTAGE) != 0);
    add_bool("DisplayIbat", (config.configurable_parameters & BATTERY_CURRENT) != 0);
    add_bool("DisplayVext", (config.configurable_parameters & EXTERNAL_VOLTAGE) != 0);
    add_bool("DisplayIext", (config.configurable_parameters & EXTERNAL_CURRENT) != 0);
    add_bool("DisplayChargeState", (config.configurable_parameters & CHARGE_STATE) != 0);
    add_bool("DisplayDepth", (config.configurable_parameters & DEPTH) != 0);
    add_bool("DisplaySalinity",
        (config.configurable_parameters & SALINITY) != 0);
    add_bool("DisplayDensity",
        (config.configurable_parameters & DENSITY) != 0);
    add_bool("DisplaySoundVelocity",
        (config.configurable_parameters & CALCULATED_SOUND_VELOCITY) != 0);

    add_bool("DeriveDepth", (config.derived_parameters & DEPTH_FROM_PRESSURE) != 0);
    add_bool("DeriveSalinity_C",
        (config.derived_parameters & SALINITY_FROM_CONDUCTIVITY) != 0);
    add_bool("DeriveSalinity_SV",
        (config.derived_parameters & SALINITY_FROM_SOUND_VELOCITY) != 0);
    add_bool("DeriveDensity", (config.derived_parameters & DENSITY_FROM_SALINITY) != 0);
    add_bool("DeriveSoundvelocity",
        (config.derived_parameters & SOUND_VELOCITY_FROM_SALINITY) != 0);

    out += "MonitorFormat=" +
           std::string(
               config.monitor_parameters.monitor_format == COLUMNS ? "columns" : "amlx") +
           "\n";
    add_bool("RobustMonitor", config.monitor_parameters.robust);
    out += "AutoMonitor=" +
           std::to_string(
               config.monitor_parameters.auto_start_after_inactivity.toSeconds()) +
           "\n";

    out += ">\n";
    return out;
}

TEST_F(TestDriverStartMeasuring, it_configures_successfully_when_no_errors_are_returned)
{
    Configuration config;
    initDriver(config);

    auto commands = config.configurationCommands();
    std::string mock_responses;
    for (size_t i = 0; i < commands.size(); ++i) {
        mock_responses += "Command successful\n>\n";
    }
    mock_responses += mockDisplayOptions(config);
    writeMockData(mock_responses);

    ASSERT_NO_THROW(driver->configure());
}

TEST_F(TestDriverStartMeasuring, it_stops_measuring_before_configuring)
{
    Configuration config;
    config.configurable_parameters = DATE | TIME;
    initDriver(config);

    writeMockData("[MeasurementMetadata]\n"
                  "Columns=Date,Time,Cond,TempCT,Pressure\n"
                  "Units=yyyy-mm-dd,hh:mm:ss.ss,mS/cm,C,dBar\n"
                  "[MeasurementData]\n>\n>");
    auto metadata = driver->displaySensorsParsed();
    ASSERT_NO_THROW(driver->startMeasuring(metadata));
    ASSERT_EQ(readWrittenCommand(), "display sensors\rmonitor\r");

    auto commands = config.configurationCommands();
    std::string mock_responses;
    for (size_t i = 0; i < commands.size(); ++i) {
        mock_responses += "Command successful\n>\n";
    }
    mock_responses += mockDisplayOptions(config);
    writeMockData(mock_responses);
    ASSERT_NO_THROW(driver->configure());
    ASSERT_EQ("\r\n\r\n\r\n", readWrittenCommand().substr(0, 6));
}

TEST_F(TestDriverStartMeasuring,
    it_throws_if_the_device_returns_an_error_during_configuration)
{
    Configuration config;
    initDriver(config);

    auto commands = config.configurationCommands();
    std::string mock_responses;
    mock_responses += "Command successful\n>\n";
    mock_responses += "Error: value out of range\n>\n";

    writeMockData(mock_responses);

    ASSERT_THROW(driver->configure(), std::runtime_error);
}

TEST_F(TestDriverStartMeasuring, it_streams_and_parses_conductivity_and_temperature)
{
    Configuration config;
    config.configurable_parameters = DATE | TIME;
    initDriver(config);

    writeMockData("[MeasurementMetadata]\n"
                  "Columns=Date,Time,Cond,TempCT,Pressure\n"
                  "Units=yyyy-mm-dd,hh:mm:ss.ss,mS/cm,C,dBar\n"
                  "[MeasurementData]\n>\n>");
    auto metadata = driver->displaySensorsParsed();
    ASSERT_NO_THROW(driver->startMeasuring(metadata));
    ASSERT_EQ(readWrittenCommand(), "display sensors\rmonitor\r");

    std::string line = withChecksum("2026-09-16,11:26:01.10,35.40,21.20,10.0") + "\n";
    writeMockData(line);

    auto m = driver->readMeasurements();
    ASSERT_TRUE(m.has_value());

    base::Time expected_time = base::Time::fromTimeValues(2026, 9, 16, 11, 26, 1, 100, 0);
    ASSERT_EQ(expected_time, m->time);
    ASSERT_NEAR(3.54, m->conductivity, 1e-5);
    ASSERT_NEAR(21.20, m->temperature.getCelsius(), 1e-5);
    ASSERT_NEAR(1.0, m->pressure.toBar(), 1e-5);
}

TEST(DriverTest, it_parses_display_sensors_text_correctly)
{
    std::string text =
        "[SensorMetaData]\n"
        "Columns=Port,Model,SerialNumber,Firmware,Parameter,Units,CalDate,CalTime,"
        "Accuracy,RangeMin,RangeMax\n"
        "[SensorData]\n"
        "1,SV-Xchange,12345,1.2,SV,m/s,2026-09-16,11:26:00,0.01,1375.0,1625.0\n"
        "2,P-Xchange,54321,2.0,Pressure,dBar,2026-09-16,11:26:00,0.05,0.0,500.0\n"
        "[MeasurementMetadata]\n"
        "Columns = Date, Time, SV, Depth, Salinity, Density\n"
        "Units = yyyy-mm-dd, hh:mm:ss.ss, m/s, m, PSU, kg/m3\n"
        ">\n";

    ParsedDisplaySensors parsed = parseDisplaySensors(text);

    // Verify SensorMetadata
    ASSERT_EQ(11, parsed.sensor_metadata.size());
    ASSERT_EQ("Port", parsed.sensor_metadata[0]);
    ASSERT_EQ("Parameter", parsed.sensor_metadata[4]);

    // Verify SensorData
    ASSERT_EQ(2, parsed.sensor_data.size());
    ASSERT_EQ("1", parsed.sensor_data[0].port);
    ASSERT_EQ("SV-Xchange", parsed.sensor_data[0].model);
    ASSERT_EQ("12345", parsed.sensor_data[0].serial_number);
    ASSERT_EQ("1.2", parsed.sensor_data[0].firmware);
    ASSERT_EQ("SV", parsed.sensor_data[0].parameter);
    ASSERT_EQ("m/s", parsed.sensor_data[0].units);
    ASSERT_EQ(base::Time::fromString("2026-09-16 11:26:00",
                  base::Time::Seconds,
                  "%Y-%m-%d %H:%M:%S"),
        parsed.sensor_data[0].calibration_date);
    ASSERT_EQ("0.01", parsed.sensor_data[0].accuracy);
    ASSERT_EQ(1375.0, parsed.sensor_data[0].range_min);
    ASSERT_EQ(1625.0, parsed.sensor_data[0].range_max);

    ASSERT_EQ("2", parsed.sensor_data[1].port);
    ASSERT_EQ("P-Xchange", parsed.sensor_data[1].model);

    // Verify MeasurementMetadata
    ASSERT_EQ(6, parsed.measurement_metadata.columns.size());
    ASSERT_EQ(MEASURE_DATE, parsed.measurement_metadata.columns[0]);
    ASSERT_EQ(MEASURE_SOUND_VELOCITY, parsed.measurement_metadata.columns[2]);

    ASSERT_EQ(6, parsed.measurement_metadata.units.size());
    ASSERT_EQ("yyyy-mm-dd", parsed.measurement_metadata.units[0]);
    ASSERT_EQ("PSU", parsed.measurement_metadata.units[4]);
}

TEST(DriverTest, it_parses_all_remaining_telemetry_columns)
{
    std::string payload = "2026-09-16,11:26:01.10,1.25,12.4,0.45,done,35.12,1024.5*27";
    Measurements m = Driver::parseMeasurementLine(payload,
        {MEASURE_DATE,
            MEASURE_TIME,
            MEASURE_BATTERY_CURRENT,
            MEASURE_EXTERNAL_VOLTAGE,
            MEASURE_EXTERNAL_CURRENT,
            MEASURE_CHARGE_STATE,
            MEASURE_SALINITY,
            MEASURE_DENSITY});

    base::Time expected_time = base::Time::fromTimeValues(2026, 9, 16, 11, 26, 1, 100, 0);
    ASSERT_EQ(expected_time, m.time);
    ASSERT_NEAR(1.25, m.battery_current, 1e-5);
    ASSERT_NEAR(12.4, m.external_voltage, 1e-5);
    ASSERT_NEAR(0.45, m.external_current, 1e-5);
    ASSERT_EQ("done", m.charge_state);
    ASSERT_NEAR(35.12, m.salinity, 1e-5);
    ASSERT_NEAR(1024.5, m.density, 1e-5);

    // Verify charge state is false when it is not "done"
    std::string payload_charging =
        "2026-09-16,11:26:01.10,1.25,12.4,0.45,charging,35.12,1024.5*38";
    Measurements m_charging = Driver::parseMeasurementLine(payload_charging,
        {MEASURE_DATE,
            MEASURE_TIME,
            MEASURE_BATTERY_CURRENT,
            MEASURE_EXTERNAL_VOLTAGE,
            MEASURE_EXTERNAL_CURRENT,
            MEASURE_CHARGE_STATE,
            MEASURE_SALINITY,
            MEASURE_DENSITY});
    ASSERT_EQ("charging", m_charging.charge_state);
}

TEST(DriverTest, it_parses_conductivity_and_temperature_measurements)
{
    std::string payload = "2026-09-16,11:26:01.10,42.53,18.75";
    std::string line = withChecksum(payload);
    Measurements m = Driver::parseMeasurementLine(line,
        {MEASURE_DATE, MEASURE_TIME, MEASURE_CONDUCTIVITY, MEASURE_TEMPERATURE_CT});

    base::Time expected_time = base::Time::fromTimeValues(2026, 9, 16, 11, 26, 1, 100, 0);
    ASSERT_EQ(expected_time, m.time);
    // Conductivity is converted from mS/cm to S/m (multiplied by 0.1)
    ASSERT_NEAR(4.253, m.conductivity, 1e-5);
    ASSERT_NEAR(18.75, m.temperature.getCelsius(), 1e-5);
    ASSERT_NEAR(291.9, m.temperature.getKelvin(), 1e-2);
}

TEST(DriverTest, it_throws_when_conductivity_or_temperature_field_is_invalid)
{
    // Invalid conductivity
    ASSERT_THROW(
        Driver::parseMeasurementLine(
            withChecksum("2026-09-16,11:26:01.10,invalid_cond,18.75"),
            {MEASURE_DATE, MEASURE_TIME, MEASURE_CONDUCTIVITY, MEASURE_TEMPERATURE_CT}),
        std::runtime_error);

    // Invalid temperature
    ASSERT_THROW(
        Driver::parseMeasurementLine(
            withChecksum("2026-09-16,11:26:01.10,42.53,invalid_temp"),
            {MEASURE_DATE, MEASURE_TIME, MEASURE_CONDUCTIVITY, MEASURE_TEMPERATURE_CT}),
        std::runtime_error);
}

TEST(DriverTest, it_maps_conductivity_and_temperature_parameter_strings)
{
    ASSERT_EQ(MEASURE_CONDUCTIVITY, stringToMeasuredParameter("Cond"));
    ASSERT_EQ(MEASURE_TEMPERATURE_CT, stringToMeasuredParameter("TempCT"));
    ASSERT_EQ("Cond", measuredParameterToString(MEASURE_CONDUCTIVITY));
    ASSERT_EQ("TempCT", measuredParameterToString(MEASURE_TEMPERATURE_CT));
}

TEST(DriverTest, it_maps_calculated_parameter_strings)
{
    ASSERT_EQ(MEASURE_CALC_SOUND_VELOCITY, stringToMeasuredParameter("CalcSV"));
    ASSERT_EQ(MEASURE_SALINITY, stringToMeasuredParameter("Salinity"));
    ASSERT_EQ(MEASURE_DENSITY, stringToMeasuredParameter("Density"));

    ASSERT_EQ("CalcSV", measuredParameterToString(MEASURE_CALC_SOUND_VELOCITY));
    ASSERT_EQ("Salinity", measuredParameterToString(MEASURE_SALINITY));
    ASSERT_EQ("Density", measuredParameterToString(MEASURE_DENSITY));

    ASSERT_THROW(stringToMeasuredParameter("InvalidParameter"), std::runtime_error);
    ASSERT_THROW(measuredParameterToString(static_cast<MeasuredParameters>(0x999999)),
        std::invalid_argument);
}

TEST(DriverTest, it_maps_parameters_to_configurable_measurements)
{
    ASSERT_EQ(DATE, *measuredParameterToConfigurableMeasurement(MEASURE_DATE));
    ASSERT_EQ(TIME, *measuredParameterToConfigurableMeasurement(MEASURE_TIME));
    ASSERT_EQ(BATTERY_VOLTAGE,
        *measuredParameterToConfigurableMeasurement(MEASURE_BATTERY_VOLTAGE));
    ASSERT_EQ(BATTERY_CURRENT,
        *measuredParameterToConfigurableMeasurement(MEASURE_BATTERY_CURRENT));
    ASSERT_EQ(EXTERNAL_VOLTAGE,
        *measuredParameterToConfigurableMeasurement(MEASURE_EXTERNAL_VOLTAGE));
    ASSERT_EQ(EXTERNAL_CURRENT,
        *measuredParameterToConfigurableMeasurement(MEASURE_EXTERNAL_CURRENT));
    ASSERT_EQ(CHARGE_STATE,
        *measuredParameterToConfigurableMeasurement(MEASURE_CHARGE_STATE));
    ASSERT_EQ(DEPTH, *measuredParameterToConfigurableMeasurement(MEASURE_DEPTH));
    ASSERT_EQ(SALINITY,
        *measuredParameterToConfigurableMeasurement(MEASURE_SALINITY));
    ASSERT_EQ(DENSITY,
        *measuredParameterToConfigurableMeasurement(MEASURE_DENSITY));
    ASSERT_EQ(CALCULATED_SOUND_VELOCITY,
        *measuredParameterToConfigurableMeasurement(MEASURE_CALC_SOUND_VELOCITY));

    // Non-configurable parameters must return std::nullopt
    ASSERT_FALSE(
        measuredParameterToConfigurableMeasurement(MEASURE_CONDUCTIVITY).has_value());
    ASSERT_FALSE(
        measuredParameterToConfigurableMeasurement(MEASURE_TEMPERATURE_CT).has_value());
    ASSERT_FALSE(
        measuredParameterToConfigurableMeasurement(MEASURE_PRESSURE).has_value());
    ASSERT_FALSE(
        measuredParameterToConfigurableMeasurement(MEASURE_SOUND_VELOCITY).has_value());
}

TEST(DriverTest, it_parses_all_calculated_parameters)
{
    std::string payload = "2026-09-16,11:26:01.10,1498.500,34.82,1025.35";
    std::string line = withChecksum(payload);
    Measurements m = Driver::parseMeasurementLine(line,
        {MEASURE_DATE,
            MEASURE_TIME,
            MEASURE_CALC_SOUND_VELOCITY,
            MEASURE_SALINITY,
            MEASURE_DENSITY});

    base::Time expected_time = base::Time::fromTimeValues(2026, 9, 16, 11, 26, 1, 100, 0);
    ASSERT_EQ(expected_time, m.time);
    ASSERT_NEAR(1498.5, m.calc_sound_velocity, 1e-3);
    ASSERT_NEAR(34.82, m.salinity, 1e-5);
    ASSERT_NEAR(1025.35, m.density, 1e-5);
}

TEST(DriverTest, it_parses_display_sensors_with_conductivity_and_temperature)
{
    std::string text =
        "[SensorMetaData]\n"
        "Columns=Port,Model,SerialNumber,Firmware,Parameter,Units,CalDate,CalTime,"
        "Accuracy,RangeMin,RangeMax\n"
        "[SensorData]\n"
        "1,CT-Xchange,98765,1.0,Conductivity,mS/cm,2026-09-16,11:26:00,0.01,0.0,70.0\n"
        "2,CT-Xchange,98765,1.0,TempCT,C,2026-09-16,11:26:00,0.005,-2.0,35.0\n"
        "[MeasurementMetadata]\n"
        "Columns = Date,Time,Cond,TempCT,Pressure\n"
        "Units = yyyy-mm-dd,hh:mm:ss.ss,mS/cm,C,dBar\n"
        ">\n";

    ParsedDisplaySensors parsed = parseDisplaySensors(text);

    ASSERT_EQ(2, parsed.sensor_data.size());
    ASSERT_EQ("CT-Xchange", parsed.sensor_data[0].model);
    ASSERT_EQ("Conductivity", parsed.sensor_data[0].parameter);
    ASSERT_EQ("mS/cm", parsed.sensor_data[0].units);
    ASSERT_EQ(0.0, parsed.sensor_data[0].range_min);
    ASSERT_EQ(70.0, parsed.sensor_data[0].range_max);

    ASSERT_EQ("TempCT", parsed.sensor_data[1].parameter);
    ASSERT_EQ("C", parsed.sensor_data[1].units);
    ASSERT_EQ(-2.0, parsed.sensor_data[1].range_min);
    ASSERT_EQ(35.0, parsed.sensor_data[1].range_max);

    ASSERT_EQ(5, parsed.measurement_metadata.columns.size());
    ASSERT_EQ(MEASURE_DATE, parsed.measurement_metadata.columns[0]);
    ASSERT_EQ(MEASURE_TIME, parsed.measurement_metadata.columns[1]);
    ASSERT_EQ(MEASURE_CONDUCTIVITY, parsed.measurement_metadata.columns[2]);
    ASSERT_EQ(MEASURE_TEMPERATURE_CT, parsed.measurement_metadata.columns[3]);
    ASSERT_EQ(MEASURE_PRESSURE, parsed.measurement_metadata.columns[4]);

    ASSERT_EQ("mS/cm", parsed.measurement_metadata.units[2]);
    ASSERT_EQ("C", parsed.measurement_metadata.units[3]);
}

TEST(ConfigurationTest, it_validates_burst_limits_correctly)
{
    Configuration config;
    config.sampling_mode = BURST;
    config.sampling_trigger.mode = BY_TIME;
    config.sampling_trigger.samples_per_s = 5.0f;
    config.burst_parameters.burst_interval = base::Time::fromSeconds(10);
    config.burst_parameters.samples_per_burst = 10;

    // Valid burst config
    ASSERT_NO_THROW(config.validate());

    // Trigger must be BY_TIME in burst mode
    config.sampling_trigger.mode = BY_SOUND_VELOCITY_INCREMENT;
    ASSERT_THROW(config.validate(), ConfigurationError);
    config.sampling_trigger.mode = BY_TIME;

    // Burst interval minimum 5s
    config.burst_parameters.burst_interval = base::Time::fromSeconds(4);
    ASSERT_THROW(config.validate(), ConfigurationError);
    config.burst_parameters.burst_interval = base::Time::fromSeconds(10);

    // Burst interval maximum 14400s
    config.burst_parameters.burst_interval = base::Time::fromSeconds(14401);
    ASSERT_THROW(config.validate(), ConfigurationError);
    config.burst_parameters.burst_interval = base::Time::fromSeconds(10);

    // Samples per burst minimum 2
    config.burst_parameters.samples_per_burst = 1;
    ASSERT_THROW(config.validate(), ConfigurationError);
    config.burst_parameters.samples_per_burst = 10;

    // Samples per burst maximum 1200
    config.burst_parameters.samples_per_burst = 1201;
    ASSERT_THROW(config.validate(), ConfigurationError);
    config.burst_parameters.samples_per_burst = 10;

    // Samples per second must be > 0 and <= 20
    config.sampling_trigger.samples_per_s = -1.0f;
    ASSERT_THROW(config.validate(), ConfigurationError);
    config.sampling_trigger.samples_per_s = 21.0f;
    ASSERT_THROW(config.validate(), ConfigurationError);
    config.sampling_trigger.samples_per_s = 5.0f;

    // Burst duration cannot exceed burst interval
    config.burst_parameters.burst_interval = base::Time::fromSeconds(9);
    config.burst_parameters.samples_per_burst = 50;
    ASSERT_THROW(config.validate(), ConfigurationError);
}

TEST(ConfigurationTest, it_validates_single_mode_triggers)
{
    Configuration config;
    config.sampling_mode = SINGLE;

    // Valid SINGLE BY_TIME trigger
    config.sampling_trigger.mode = BY_TIME;
    config.sampling_trigger.samples_per_s = 10.0f;
    ASSERT_NO_THROW(config.validate());

    // Invalid SINGLE BY_TIME: rate too high
    config.sampling_trigger.samples_per_s = 25.0f;
    ASSERT_THROW(config.validate(), ConfigurationError);

    // Invalid SINGLE BY_TIME: rate negative
    config.sampling_trigger.samples_per_s = -1.0f;
    ASSERT_THROW(config.validate(), ConfigurationError);
    config.sampling_trigger.samples_per_s = 10.0f;

    // BY_SOUND_VELOCITY_INCREMENT: increment cannot be 0
    config.sampling_trigger.mode = BY_SOUND_VELOCITY_INCREMENT;
    config.sampling_trigger.sound_velocity_increment = 0.0f;
    ASSERT_THROW(config.validate(), ConfigurationError);
    config.sampling_trigger.sound_velocity_increment = 0.5f;
    ASSERT_NO_THROW(config.validate());

    // BY_PRESSURE_INCREMENT: increment cannot be 0
    config.sampling_trigger.mode = BY_PRESSURE_INCREMENT;
    config.sampling_trigger.pressure_increment = base::Pressure::fromBar(0);
    ASSERT_THROW(config.validate(), ConfigurationError);
    config.sampling_trigger.pressure_increment = base::Pressure::fromBar(10.0f);
    ASSERT_NO_THROW(config.validate());
}

TEST(ConfigurationTest, it_parses_display_options_correctly)
{
    std::string text = "[Header]\n"
                       "ScanMode=Burst\n"
                       "ScanTrigger=P Inc\n"
                       "SensorSampleRate=2.5\n"
                       "SensorSampleRateUnits=/sec\n"
                       "SoundInc=0.15\n"
                       "PressureInc=0.8\n"
                       "BurstIntervalSecs=3600.0\n"
                       "BurstSamples=100\n"
                       "BurstMonitor=Average\n"
                       "DisplayDate=yes\n"
                       "DisplayTime=yes\n"
                       "DisplayVbat=no\n"
                       "DisplayIbat=yes\n"
                       "DisplayVext=no\n"
                       "DisplayIext=yes\n"
                       "DisplayChargeState=no\n"
                       "DisplayDepth=yes\n"
                       "DisplaySalinity=no\n"
                       "DisplayDensity=yes\n"
                       "DisplaySoundVelocity=yes\n"
                       "DeriveDepth=yes\n"
                       "DeriveSalinity_C=no\n"
                       "DeriveSalinity_SV=yes\n"
                       "DeriveDensity=no\n"
                       "DeriveSoundvelocity=yes\n"
                       "MonitorFormat=amlx\n"
                       "RobustMonitor=yes\n"
                       "AutoMonitor=60.0\n"
                       ">\n";

    Configuration config = parseDisplayOptions(text);

    ASSERT_EQ(BURST, config.sampling_mode);
    ASSERT_EQ(BY_PRESSURE_INCREMENT, config.sampling_trigger.mode);
    ASSERT_NEAR(2.5f, config.sampling_trigger.samples_per_s, 1e-5);
    ASSERT_NEAR(0.15f, config.sampling_trigger.sound_velocity_increment, 1e-5);
    ASSERT_NEAR(0.08f, config.sampling_trigger.pressure_increment.toBar(), 1e-5);
    ASSERT_EQ(3600.0, config.burst_parameters.burst_interval.toSeconds());
    ASSERT_EQ(100, config.burst_parameters.samples_per_burst);
    ASSERT_EQ(AVERAGE, config.burst_parameters.monitor);

    // Verify bitfields
    ASSERT_TRUE((config.configurable_parameters & DATE) != 0);
    ASSERT_TRUE((config.configurable_parameters & TIME) != 0);
    ASSERT_FALSE((config.configurable_parameters & BATTERY_VOLTAGE) != 0);
    ASSERT_TRUE((config.configurable_parameters & BATTERY_CURRENT) != 0);
    ASSERT_FALSE((config.configurable_parameters & EXTERNAL_VOLTAGE) != 0);
    ASSERT_TRUE((config.configurable_parameters & EXTERNAL_CURRENT) != 0);
    ASSERT_FALSE((config.configurable_parameters & CHARGE_STATE) != 0);
    ASSERT_TRUE((config.configurable_parameters & DEPTH) != 0);
    ASSERT_FALSE((config.configurable_parameters & SALINITY) != 0);
    ASSERT_TRUE((config.configurable_parameters & DENSITY) != 0);
    ASSERT_TRUE((config.configurable_parameters & CALCULATED_SOUND_VELOCITY) != 0);

    ASSERT_TRUE((config.derived_parameters & DEPTH_FROM_PRESSURE) != 0);
    ASSERT_FALSE((config.derived_parameters & SALINITY_FROM_CONDUCTIVITY) != 0);
    ASSERT_TRUE((config.derived_parameters & SALINITY_FROM_SOUND_VELOCITY) != 0);
    ASSERT_FALSE((config.derived_parameters & DENSITY_FROM_SALINITY) != 0);
    ASSERT_TRUE((config.derived_parameters & SOUND_VELOCITY_FROM_SALINITY) != 0);

    ASSERT_EQ(AMLX, config.monitor_parameters.monitor_format);
    ASSERT_TRUE(config.monitor_parameters.robust);
    ASSERT_EQ(60.0, config.monitor_parameters.auto_start_after_inactivity.toSeconds());
}

double parseSampleRate(std::string const& rate, std::string const& units)
{
    std::string text = "[Header]\n"
                       "ScanMode=Single\n"
                       "ScanTrigger=Time\n"
                       "SensorSampleRate=" +
                       rate + "\n";
    if (!units.empty()) {
        text += "SensorSampleRateUnits=" + units + "\n";
    }
    text += ">\n";
    Configuration config = parseDisplayOptions(text);
    return config.sampling_trigger.samples_per_s;
}

TEST(ConfigurationTest, it_parses_sample_rate_units_correctly)
{

    // Frequency per second: /sec, /second
    ASSERT_NEAR(20.0, parseSampleRate("20", "/sec"), 1e-5);
    ASSERT_NEAR(2.0, parseSampleRate("2", "/sec"), 1e-5);
    ASSERT_NEAR(2.5, parseSampleRate("2.5", "/second"), 1e-5);

    // Period in seconds: sec, seconds
    ASSERT_NEAR(0.5, parseSampleRate("2", "seconds"), 1e-5);
    ASSERT_NEAR(0.1, parseSampleRate("10", "sec"), 1e-5);
    ASSERT_NEAR(1.0, parseSampleRate("1", "seconds"), 1e-5);

    // Frequency per minute: /min, /minute
    ASSERT_NEAR(0.5, parseSampleRate("30", "/min"), 1e-5);
    ASSERT_NEAR(1.0, parseSampleRate("60", "/minute"), 1e-5);
    ASSERT_NEAR(0.1, parseSampleRate("6", "/min"), 1e-5);

    // Period in minutes: min, minutes (1 / (60 * rate))
    ASSERT_NEAR(1.0 / 120.0, parseSampleRate("2", "minutes"), 1e-7);
    ASSERT_NEAR(1.0 / 60.0, parseSampleRate("1", "min"), 1e-7);
    ASSERT_NEAR(1.0 / 600.0, parseSampleRate("10", "minutes"), 1e-7);

    // Frequency per hour: /hour
    ASSERT_NEAR(360.0 / 3600.0, parseSampleRate("360", "/hour"), 1e-5);
    ASSERT_NEAR(1800.0 / 3600.0, parseSampleRate("1800", "/hour"), 1e-5);

    // Period in hours: hours (1 / (3600 * rate))
    ASSERT_NEAR(1.0 / 7200.0, parseSampleRate("2", "hours"), 1e-9);
    ASSERT_NEAR(1.0 / 3600.0, parseSampleRate("1", "hours"), 1e-9);

    // Max frequency
    ASSERT_NEAR(20.0, parseSampleRate("0", "max"), 1e-5);

    // Default when units are omitted
    ASSERT_NEAR(5.0, parseSampleRate("5", ""), 1e-5);
}

TEST(ConfigurationTest, it_parses_real_world_aml_display_options)
{
    // Verbatim text extracted from display options in aml_log_2026-09-16_11-26-01.aml
    std::string text = "CfgSaveAlarmSec=1\n"
                       "BatShutdownThres=6.20\n"
                       "BatWarningThres=6.90\n"
                       "Model=AML-3\n"
                       "SerialNumber=A30648\n"
                       "WifiSsid=AML_A30648\n"
                       "WapStopDelaySec=60\n"
                       "UpdateStatus=0\n"
                       "MinimumSleepTimeSecs=40\n"
                       "MuxVersion=3.1.9\n"
                       "HardwareVersion=01\n"
                       "Firmware=3.1.2\n"
                       "USBMacAddress=\n"
                       "Type=Logger\n"
                       "WakeOnPower=no\n"
                       "BatVNoBoot=0.00\n"
                       "BatINoBoot=0\n"
                       "ChgIntEna=yes\n"
                       "PWRRev=2\n"
                       "GPSEnabled=yes\n"
                       "WiFiEnabled=yes\n"
                       "UserBaudrate=115200\n"
                       "SampleRateHzMax=20\n"
                       "SensorSampleRate=2\n"
                       "SensorSampleRateUnits=/sec\n"
                       "ScanRateMillisecs=500\n"
                       "SampleRateMillisecs=50\n"
                       "SampleScanRatio=10\n"
                       "BurstIntervalSecs=30\n"
                       "BurstSamples=10\n"
                       "BurstMonitor=Samples\n"
                       "ScanTrigger=Time\n"
                       "ScanMode=Single\n"
                       "LogMode=Auto\n"
                       "LogFileType=Columns\n"
                       "DateFormat=yyyy-mm-dd\n"
                       "WifiPassword=A30648A30648\n"
                       "GnssMgaDbdAssist=yes\n"
                       "GnssOfflineAssist=yes\n"
                       "LocationMode=Instrument\n"
                       "Latitude=0.00000\n"
                       "Longitude=0.00000\n"
                       "SvWaterThreshold=1000.00\n"
                       "SvWetCount=3\n"
                       "SvDryCount=7\n"
                       "CndWaterThreshold=0.30\n"
                       "CndWetCount=3\n"
                       "CndDryCount=7\n"
                       "PrsWaterThreshold=99999.00\n"
                       "PrsWetCount=3\n"
                       "PrsDryCount=7\n"
                       "SoundInc=0.00\n"
                       "PressureInc=0.50\n"
                       "DeriveDensity=no\n"
                       "DeriveDepth=yes\n"
                       "DeriveSoundvelocity=yes\n"
                       "DeriveSalinity_C=no\n"
                       "DeriveSalinity_SV=no\n"
                       "DisplayDate=yes\n"
                       "DisplayTime=yes\n"
                       "DisplayBattery=no\n"
                       "DisplayDensity=no\n"
                       "DisplayDepth=yes\n"
                       "DisplaySalinity=no\n"
                       "DisplaySoundVelocity=yes\n"
                       "DisplayRawValues=yes\n"
                       "RelayMode=RS232 mode\n"
                       "UsePressureOffset=no\n"
                       "PowerOffTimeout=0\n"
                       "MonitorFormat=columns\n"
                       "MonitorCustomColumns=\n"
                       "MonitorDelimiter=comma\n"
                       "AutoMonitor=0\n"
                       "StartupMonitor=no\n"
                       "RobustMonitor=no\n"
                       "MonitorLog=no\n"
                       "MonitorChecksum=no\n"
                       "SleepMode=no\n"
                       "SleepDelay=5\n"
                       "StartupPrompt=yes\n"
                       "SendWakeUpEnable=no\n"
                       "SendWakeUpDelay=0\n"
                       "SendWakeUpChars=\n"
                       "SDfilesys=ext4\n"
                       "TotalMemory=29288869888\n"
                       "MemoryUsed=83857408\n"
                       "UvEnabled=no\n"
                       "UvOnTime=0\n"
                       "UvOffTime=0\n"
                       "GPSLatitude=-25.50151\n"
                       "GPSLongitude=-48.51445\n"
                       "GPSHDOP=0.57\n"
                       "GeoLocationSource=Instrument\n"
                       ">\n";

    Configuration config = parseDisplayOptions(text);

    ASSERT_EQ(SINGLE, config.sampling_mode);
    ASSERT_EQ(BY_TIME, config.sampling_trigger.mode);
    ASSERT_NEAR(2.0, config.sampling_trigger.samples_per_s, 1e-5);
    ASSERT_NEAR(0.05, config.sampling_trigger.pressure_increment.toBar(), 1e-5);
    ASSERT_EQ(30.0, config.burst_parameters.burst_interval.toSeconds());
    ASSERT_EQ(10, config.burst_parameters.samples_per_burst);
    ASSERT_EQ(SAMPLES, config.burst_parameters.monitor);

    ASSERT_TRUE((config.configurable_parameters & DATE) != 0);
    ASSERT_TRUE((config.configurable_parameters & TIME) != 0);
    ASSERT_TRUE((config.configurable_parameters & DEPTH) != 0);
    ASSERT_TRUE((config.configurable_parameters & CALCULATED_SOUND_VELOCITY) != 0);
    ASSERT_FALSE((config.configurable_parameters & BATTERY_VOLTAGE) != 0);
    ASSERT_FALSE((config.configurable_parameters & SALINITY) != 0);
    ASSERT_FALSE((config.configurable_parameters & DENSITY) != 0);

    ASSERT_TRUE((config.derived_parameters & DEPTH_FROM_PRESSURE) != 0);
    ASSERT_TRUE((config.derived_parameters & SOUND_VELOCITY_FROM_SALINITY) != 0);
    ASSERT_FALSE((config.derived_parameters & SALINITY_FROM_CONDUCTIVITY) != 0);
    ASSERT_FALSE((config.derived_parameters & SALINITY_FROM_SOUND_VELOCITY) != 0);
    ASSERT_FALSE((config.derived_parameters & DENSITY_FROM_SALINITY) != 0);

    ASSERT_EQ(COLUMNS, config.monitor_parameters.monitor_format);
    ASSERT_FALSE(config.monitor_parameters.robust);
    ASSERT_EQ(0.0, config.monitor_parameters.auto_start_after_inactivity.toSeconds());
}

TEST(ConfigurationTest, it_parses_derive_salinity_from_conductivity_in_display_options)
{
    std::string text_enabled = "[Header]\n"
                               "DeriveSalinity_C=yes\n"
                               ">\n";
    Configuration config_enabled = parseDisplayOptions(text_enabled);
    ASSERT_TRUE((config_enabled.derived_parameters & SALINITY_FROM_CONDUCTIVITY) != 0);

    std::string text_disabled = "[Header]\n"
                                "DeriveSalinity_C=no\n"
                                ">\n";
    Configuration config_disabled = parseDisplayOptions(text_disabled);
    ASSERT_FALSE((config_disabled.derived_parameters & SALINITY_FROM_CONDUCTIVITY) != 0);
}

TEST(CLIModeTest, it_generates_sample_rate_command_for_frequencies_at_or_above_1hz)
{
    ASSERT_EQ("set sample 20 /second", samplePerSecondCommand(20.0f));
    ASSERT_EQ("set sample 2 /second", samplePerSecondCommand(2.0f));
    ASSERT_EQ("set sample 1 /second", samplePerSecondCommand(1.0f));
}

TEST(CLIModeTest, it_generates_sample_rate_command_for_intervals_in_seconds)
{
    ASSERT_EQ("set sample 2 seconds", samplePerSecondCommand(0.5f));
    ASSERT_EQ("set sample 10 seconds", samplePerSecondCommand(0.1f));
    ASSERT_EQ("set sample 50 seconds", samplePerSecondCommand(1.0f / 50.0f));
}

TEST(CLIModeTest, it_generates_sample_rate_command_for_intervals_in_minutes)
{
    ASSERT_EQ("set sample 2 minutes", samplePerSecondCommand(1.0f / 120.0f));
    ASSERT_EQ("set sample 10 minutes", samplePerSecondCommand(1.0f / 600.0f));
    ASSERT_EQ("set sample 30 minutes", samplePerSecondCommand(1.0f / 1800.0f));
}

TEST(CLIModeTest, it_generates_sample_rate_command_for_intervals_in_hours)
{
    ASSERT_EQ("set sample 2 hours", samplePerSecondCommand(1.0f / 7200.0f));
    ASSERT_EQ("set sample 4 hours", samplePerSecondCommand(1.0f / 14400.0f));
}

TEST(CLIModeTest, it_generates_single_sampling_mode_commands)
{
    SamplingTriggerParameters trigger;
    trigger.mode = BY_TIME;
    trigger.samples_per_s = 5.0f;

    auto cmds_time = singleSamplingModeCommands(trigger);
    ASSERT_EQ(3, cmds_time.size());
    ASSERT_EQ("set scan mode single", cmds_time[0]);
    ASSERT_EQ("set trigger time", cmds_time[1]);
    ASSERT_EQ("set sample 5 /second", cmds_time[2]);

    trigger.mode = BY_SOUND_VELOCITY_INCREMENT;
    trigger.sound_velocity_increment = 0.25f;
    auto cmds_sv = singleSamplingModeCommands(trigger);
    ASSERT_EQ(3, cmds_sv.size());
    ASSERT_EQ("set scan mode single", cmds_sv[0]);
    ASSERT_EQ("set trigger sound", cmds_sv[1]);
    ASSERT_EQ("set sound inc 0.25", cmds_sv[2]);

    trigger.mode = BY_PRESSURE_INCREMENT;
    trigger.pressure_increment = base::Pressure::fromBar(0.1); // 1.0 dbar
    auto cmds_p = singleSamplingModeCommands(trigger);
    ASSERT_EQ(3, cmds_p.size());
    ASSERT_EQ("set scan mode single", cmds_p[0]);
    ASSERT_EQ("set trigger pressure", cmds_p[1]);
    ASSERT_EQ("set pressure inc 1", cmds_p[2]);
}

TEST(CLIModeTest, it_generates_burst_sampling_mode_commands)
{
    SamplingTriggerParameters trigger;
    trigger.mode = BY_TIME;
    trigger.samples_per_s = 10.0f;

    BurstModeParameters burst;
    burst.burst_interval = base::Time::fromSeconds(60);
    burst.samples_per_burst = 20;
    burst.monitor = SAMPLES;

    auto cmds = burstSamplingModeCommands(trigger, burst);
    ASSERT_EQ(6, cmds.size());
    ASSERT_EQ("set scan mode burst", cmds[0]);
    ASSERT_EQ("set trigger time", cmds[1]);
    ASSERT_EQ("set sample 10 /second", cmds[2]);
    ASSERT_EQ("set burst interval 60", cmds[3]);
    ASSERT_EQ("set burst samples 20", cmds[4]);
    ASSERT_EQ("set burst monitor samples", cmds[5]);

    burst.monitor = AVERAGE;
    auto cmds_avg = burstSamplingModeCommands(trigger, burst);
    ASSERT_EQ("set burst monitor average", cmds_avg[5]);
}

TEST(CLIModeTest, it_generates_measuring_command)
{
    ASSERT_EQ("monitor", measureCommand(COLUMNS));
    ASSERT_EQ("mmonitor", measureCommand(AMLX));
}

TEST(CLIModeTest, it_checks_prompts_correctly)
{
    ASSERT_TRUE(isPrompt(">"));
    ASSERT_TRUE(isPrompt("> "));
    ASSERT_FALSE(isPrompt("data"));
    ASSERT_FALSE(isPrompt(""));
}

TEST(CLIModeTest, it_generates_monitoring_parameters_commands)
{
    MonitoringParameters params;
    params.monitor_format = COLUMNS;
    params.robust = false;
    params.auto_start_after_inactivity = base::Time::fromSeconds(30);

    auto cmds = monitoringParametersCommands(params);
    ASSERT_EQ(6, cmds.size());
    ASSERT_EQ("set monitor format columns", cmds[0]);
    ASSERT_EQ("set monitor robust n", cmds[1]);
    ASSERT_EQ("set monitor auto 30", cmds[2]);
    ASSERT_EQ("set monitor startup n", cmds[3]);
    ASSERT_EQ("set monitor checksum y", cmds[4]);
    ASSERT_EQ("set monitor delimiter comma", cmds[5]);

    params.monitor_format = AMLX;
    params.robust = true;
    auto cmds_amlx = monitoringParametersCommands(params);
    ASSERT_EQ("set monitor format amlx", cmds_amlx[0]);
    ASSERT_EQ("set monitor robust y", cmds_amlx[1]);
}

TEST(CLIModeTest, it_generates_derived_parameters_commands)
{
    // None enabled
    auto cmds_none = derivedParametersCommands(0);
    ASSERT_EQ(5, cmds_none.size());
    ASSERT_EQ("set derive depth n", cmds_none[0]);
    ASSERT_EQ("set derive salc n", cmds_none[1]);
    ASSERT_EQ("set derive salsv n", cmds_none[2]);
    ASSERT_EQ("set derive density n", cmds_none[3]);
    ASSERT_EQ("set derive sv n", cmds_none[4]);

    // SALINITY_FROM_CONDUCTIVITY enabled
    auto cmds_salc = derivedParametersCommands(SALINITY_FROM_CONDUCTIVITY);
    ASSERT_EQ(5, cmds_salc.size());
    ASSERT_EQ("set derive depth n", cmds_salc[0]);
    ASSERT_EQ("set derive salc y", cmds_salc[1]);
    ASSERT_EQ("set derive salsv n", cmds_salc[2]);
    ASSERT_EQ("set derive density n", cmds_salc[3]);
    ASSERT_EQ("set derive sv n", cmds_salc[4]);

    // Combined flags
    auto cmds_combo =
        derivedParametersCommands(DEPTH_FROM_PRESSURE | SALINITY_FROM_CONDUCTIVITY);
    ASSERT_EQ(5, cmds_combo.size());
    ASSERT_EQ("set derive depth y", cmds_combo[0]);
    ASSERT_EQ("set derive salc y", cmds_combo[1]);
    ASSERT_EQ("set derive salsv n", cmds_combo[2]);
    ASSERT_EQ("set derive density n", cmds_combo[3]);
    ASSERT_EQ("set derive sv n", cmds_combo[4]);
}

TEST(CLIModeTest, it_generates_configurable_measurement_commands)
{
    // None enabled
    auto cmds_none = configurableMeasurementCommands(0);
    ASSERT_EQ(11, cmds_none.size());
    ASSERT_EQ("set scan nodate", cmds_none[0]);
    ASSERT_EQ("set scan notime", cmds_none[1]);
    ASSERT_EQ("set scan novbat", cmds_none[2]);
    ASSERT_EQ("set scan noibat", cmds_none[3]);
    ASSERT_EQ("set scan novext", cmds_none[4]);
    ASSERT_EQ("set scan noiext", cmds_none[5]);
    ASSERT_EQ("set scan nochargestate", cmds_none[6]);
    ASSERT_EQ("set scan nodep", cmds_none[7]);
    ASSERT_EQ("set scan nosal", cmds_none[8]);
    ASSERT_EQ("set scan noden", cmds_none[9]);
    ASSERT_EQ("set scan nosound", cmds_none[10]);

    // DEPTH and CALCULATED_SOUND_VELOCITY enabled
    auto cmds = configurableMeasurementCommands(DEPTH | CALCULATED_SOUND_VELOCITY);
    ASSERT_EQ(11, cmds.size());
    ASSERT_EQ("set scan dep", cmds[7]);
    ASSERT_EQ("set scan sound", cmds[10]);
}
