# 控制器航向滤波与速度计算拆分报告

保留 `Controller::update()` 的签名和调用顺序。与拆分前的 `041fed3` 对照，六项仿真和增益扫描输出逐字节一致。用相同的平滑 yaw 算速度时，2917 帧回放的三路结果逐帧一致。

[控制器接口](../README.md#航向滤波与速度计算) · [实现](../src/controller.cpp) · [回归用例](../tests/yaw_filter_test.cpp) · [复测命令](../tests/README.md#构建和运行)

## 调用顺序

- `update_yaw(raw_yaw, heading_measurement_us)` 返回平滑 yaw。传 `std::nullopt` 时只打断重捕，保留平滑值和最后采用时刻。原有门控、三帧确认和限步规则不变。
- `compute(current, desired, heading) const` 用传入的车体系朝向算航向 P。位置 P、前馈、旋转补偿和角速度覆盖沿用原逻辑。它不读取 `current.target_heading`，也不更新滤波器。
- `update()` 依次调用两者，把平滑 yaw 直接交给 `compute()`。需要定位时，调用方可在两步之间校正或积分，把当帧 θ 交给 `compute()`。控制器没有新增状态、配置项或定位库依赖。

## 分步调用回归

[航向测试](../tests/yaw_filter_test.cpp)先用 0.10 rad 初始化，再送两帧 0.45 rad。缺测后重新送两帧 0.45 rad，平滑值和采用时刻仍保持初值。此时在第三帧到来前连续算两次速度。

| 检查项 | 结果 |
| --- | --- |
| 实测 yaw 为 0.45 rad，平滑值为 0.10 rad，传入 θ 为 −0.15 rad，期望为 0.05 rad | 航向增益 3 /s，角速度为 −0.60 rad/s |
| 指定角速度 0.30 rad/s | 直接输出 0.30 rad/s |
| 再送第三帧 0.45 rad | 平滑值推进到 0.185 rad，两次速度计算均未打断重捕 |

## 兼容性验证

- Linux 主机使用 GCC 13.3.0、C++17 和 OpenCV 4.6.0。控制器 Release、Debug 的 CTest 均为 **8/8 通过**。Debug 开启 `-Wall -Wextra -Wpedantic -Werror`。独立 Release 测试中，adapter 2/2、localization 1/1、app 速度发送线程 2/2 通过。
- 从[归档回放](../../docs/performance/field/data/yaw_realign_follow_replay.csv)读取 2917 帧时戳和原始 yaw，含 1226 帧缺测。临时对照程序为三路提供相同的构造输入，交替覆盖位置、表观速度、期望位置缺失和角速度覆盖。分别运行旧版 `update()`、新版 `update()`、分步调用并传入平滑 yaw。逐帧比较 vx、vy、角速度、平滑 yaw 和最后采用时刻，全部一致。该回放验证接口兼容性，未模拟实车轨迹。
- 用 MaixCAM 的 Xuantie RISC-V musl GCC 10.2.0 和部署工程的 C906 编译参数，交叉编译控制器、配置加载器及[板端入口](../../app/tools/app-test/src/main.cpp)，链接生成航向测试程序。未上板运行。
