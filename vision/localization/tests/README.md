# localization tests

`localization_test` 测试 `localization::Localizer` 的积分推算和状态语义。只依赖 C++17 标准库，笔记本上即可运行。

| 测试组 | 覆盖范围 |
| --- | --- |
| 直线运动 | 正对参照前进、后退，d 按 vx 线性变化，θ 不变。 |
| 纯旋转 | 原地转动，θ 按 -ω·dt 变化，d 不变；θ 归一化到 [-π, π]。 |
| 横向运动 | 正对参照横移，d 不变；斜对参照横移，d 按投影变化。 |
| 边走边转 | 线速度与角速度同时非零，与手算闭式积分结果对照。 |
| 状态语义 | 未锚定时 update 不改变状态、state() 为空；set() 锚定并覆盖；reset() 回到未锚定；dt <= 0 时 update 不改变状态。 |

## 运行

在项目根目录构建主机测试目标。

```sh
cmake -S vision/localization -B /tmp/localization-test -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/localization-test --target localization_test
ctest --test-dir /tmp/localization-test --output-on-failure
```

测试实现待补，由 codex 补全/扩充具体测试内容及检查。
