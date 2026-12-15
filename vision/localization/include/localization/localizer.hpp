// Localizer 存相对参照的朝向角与垂直距离：量测覆盖纠正，速度积分推算。
#pragma once

#include <optional>

namespace localization
{
    struct State
    {
        double heading;          // rad，相对参照法线的朝向角，正对为 0，俯视逆时针为正
        double lateral_distance; // m，到参照线的垂直距离
    };

    class Localizer
    {
      public:
        // 锚定或纠正：用外界量测值覆盖当前状态。
        void set(const State &state);

        // 积分推算。vx、vy 为车体系线速度（m/s，x 前 y 左），omega 为角速度（rad/s，逆时针为正），dt 为秒。
        // 未锚定时不做任何事，dt <= 0 时不做任何事。
        void update(double vx, double vy, double omega, double dt);

        // 读当前状态，未锚定时为空。
        std::optional<State> state() const;

        // 清空锚定，回到未锚定状态。
        void reset();

      private:
        std::optional<State> state_;
    };

}  // namespace localization
