// 正式主程序：进场找 MARK、跟随投放、对正后找 TAG、后退扫 RFID。
namespace
{
    // 本轮 Auto 的阶段。每帧按阶段选一路检测和一个动作。
    enum class Stage
    {
        EnterSearchMark, // 进场旋转找 MARK
        FollowMark,      // 跟随 MARK，判断投放窗口
        SearchMark,      // MARK 丢检超时，旋转重找
        ExitAlignMark,   // 投放完成，原地对正 MARK
        ExitLateralTag,  // 向右平移找 TAG
        ExitSearchTag,   // 原地旋转找 TAG
        ExitFollowTag,   // 跟随 TAG 到退出位置
        ExitAlignTag,    // 对正 TAG 并确认位置
        Backup           // 后退扫 RFID，等电控切出 Auto
    };

    // 投放等待独立于 MARK 的跟随和搜索，切换动作时保留。
    enum class DeliverState
    {
        WaitWindow,   // 等投放窗口连续满足
        WaitAck,      // 已发投放，等动作确认
        WaitDelivered // 已确认，等投放完成事件
    };
} // namespace

int main()
{
    // 组件组装与逐帧流程待补，见 docs/main-design.md。
    return 0;
}
