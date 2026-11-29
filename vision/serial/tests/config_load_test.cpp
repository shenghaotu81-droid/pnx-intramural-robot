#include "serial/config_loader.hpp"

#include "test_support.hpp"

#include <opencv2/core.hpp>

namespace
{
    const serial::SerialConfig defaults{"/dev/ttyS1", 115200, 50, 3};

    void check_config(const std::string &label, const serial::SerialConfig &actual,
                      const serial::SerialConfig &expected)
    {
        test::check(actual.device == expected.device, label + " device 实际值 " + actual.device);
        test::check(actual.baudrate == expected.baudrate,
                    label + " baudrate 实际值 " + std::to_string(actual.baudrate));
        test::check(actual.ack_timeout_ms == expected.ack_timeout_ms,
                    label + " ack_timeout_ms 实际值 " + std::to_string(actual.ack_timeout_ms));
        test::check(actual.max_retries == expected.max_retries,
                    label + " max_retries 实际值 " + std::to_string(actual.max_retries));
    }

    void load_template()
    {
        check_config("默认构造", serial::SerialConfig{}, defaults);
        check_config("仓库模板", serial::load_serial_config("../config/serial.yaml"), defaults);
    }

    void load_all_fields()
    {
        check_config("全字段", serial::load_serial_config("config/full.yaml"),
                     {"/dev/ttyUSB7", 57600, 75, 5});
    }

    void use_defaults_for_missing_fields()
    {
        check_config("部分字段", serial::load_serial_config("config/partial.yaml"),
                     {"/dev/ttyS1", 115200, 125, 0});
        check_config("无已知字段", serial::load_serial_config("config/no_fields.yaml"), defaults);
    }

    void reject_missing_file()
    {
        const std::filesystem::path path = "config/missing.yaml";
        try
        {
            serial::load_serial_config(path);
        }
        catch (const std::runtime_error &error)
        {
            test::check(error.what() == "SERIAL_CONFIG_OPEN_FAILED:" + path.string(), error.what());
            return;
        }
        throw std::runtime_error("缺文件应抛出 std::runtime_error");
    }

    void reject_invalid_yaml()
    {
        for (const std::string path : {"config/empty.yaml", "config/comment_only.yaml",
                                       "config/malformed.yaml"})
        {
            try
            {
                serial::load_serial_config(path);
            }
            catch (const cv::Exception &)
            {
                continue; // OpenCV 版本之间诊断文本可能不同。
            }
            throw std::runtime_error(path + " 应抛出 cv::Exception");
        }
    }
}

int main()
{
    return test::run({{"结构体默认值和仓库模板", load_template},
                      {"覆盖全部配置字段", load_all_fields},
                      {"缺字段留默认值与显式零重发", use_defaults_for_missing_fields},
                      {"缺文件的异常类型与完整路径", reject_missing_file},
                      {"零字节、纯注释和非法 YAML", reject_invalid_yaml}});
}
