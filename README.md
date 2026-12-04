# 校园二手交易系统（实验三：软件实现）

南京大学 软件工程 2026 秋 · 实验三 · 241220076 殷越

根据实验二 UML 设计实现的 C++17 桌面程序（命令行交互界面，无 GUI）。
分层架构：domain（实体/状态机）→ core（数据库/时钟/哈希/错误模型）→
repo（SQLite 仓储）→ services（9 个业务服务 + 调度器）→ app（组合根）→ cli（表现层）。

## 环境要求

- Windows + MinGW-w64 g++ 14.2（或任何支持 C++17 的编译器）
- CMake ≥ 3.16
- Ninja（推荐；中文路径下 MinGW Makefiles 生成器有 GBK/UTF-8 编码问题）
- 无其他外部依赖：SQLite 3.46.1 amalgamation 已内嵌于 `third_party/sqlite3/`

## 构建与运行

```bash
cmake -G Ninja -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build

# 单元测试（32 组 / 442 断言）
cd build && ./se_tests.exe        # 或 ctest --output-on-failure

# 交互运行（数据落盘 demo.db；首次启动自动建表并种子管理员 admin/admin123）
./se_cli.exe --db demo.db

# 管道脚本演示（完整业务闭环 + 纠纷分支）
./se_cli.exe --db demo.db --quiet < ../docs/demo-script.txt
```

## 代码风格检查

```bash
cpplint --recursive include src cli tests   # 0 告警（Google C++ 风格）
```

`CPPLINT.cfg` 说明：根目录 `root=include` 用于头文件守卫校验；
`tests/CPPLINT.cfg` 过滤 `readability/check`（自研轻量断言框架，非 glog，
CHECK_EQ 建议不适用）。

## 目录结构

```
include/se/       头文件（domain/core/repo/services/app 五层）
src/              实现（与头文件同构）
cli/main.cpp      命令行表现层（help 查看全部命令）
tests/            单元与集成测试（内存数据库 + FakeClock 注入）
third_party/      SQLite amalgamation（第三方，不计入代码量）
docs/             AI 使用记录、演示脚本与输出、行数统计、cpplint 报告
UML/              实验二设计图（组件图已按 CLI 架构修订）
```

## 关键设计决策

1. 金额用 int64 分、时间用 Unix 秒（北京时间 UTC+8 自实现 civil↔days 换算）。
2. 所有状态变更经显式状态机迁移表（商品 12 事件 / 预约 5 事件），非法迁移拒绝。
3. 并发一致性（REQ-019）：单连接 FULLMUTEX + BEGIN IMMEDIATE 事务 +
   守卫更新（WHERE status=? AND version=?）+ 部分唯一索引 uq_resv_active 兜底。
4. 密码：自实现 SHA-256 + 16 字节随机盐 + 1 万轮迭代（原型级，生产应换 bcrypt/argon2）。
5. 定时任务（24h 提醒/72h 失效/48h 收货提醒/7 天移交/处罚到期恢复）全部幂等，
   由 CLI `scheduler` 命令手动触发（原型无后台线程）。
6. 权限校验全部在服务端（RequireAdminRole / LoadOwned），表现层隐藏不构成安全边界。

## 已知假设（需求未明确处的实现期决策）

- 发布限制时长默认 7 天。
- 在售商品修改关键信息 → 下架重审并级联取消有效预约。
- 下架后重新上架：关键信息未变免审核，变了重新审核。
- 交易新增 CANCELLED 终态（已确认预约被取消时交易不悬空）。
- 预约创建 expected_version=0 表示跳过版本校验（内部调用/测试用）。
