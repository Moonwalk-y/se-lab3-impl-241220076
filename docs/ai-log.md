# 实验三 AI 辅助开发记录（ai-log）

> 本文件是开发过程的原始留痕，供撰写实验报告「大模型辅助」章节时引用。
> 报告正文须由本人独立撰写（课程要求），本记录不作为报告正文。

- 模型/工具：Hermes Agent（Nous Research），底层模型 qwen4-max（阿里通义千问系列），
  桌面端对话式驱动，具备文件读写、终端执行、浏览器等工具能力。
- 开发方式：对话式「需求 → 存根+规约 → 代码 → 编译/测试反馈 → 修正」迭代，
  而非一次性生成全部代码。
- 时间：2026-12-04。

## 一、工作流程（需求→存根+规约→代码）

1. **输入准备**：先让 AI 通读实验二全部 8 张 UML（.puml 源文件）、
   需求分析澄清记录与 REQ-001~REQ-020 需求清单，再开始写代码。
   ——补充上下文是本次最重要的 prompt engineering 手段：
   UML 中的约束注释（如「同买家同商品仅一条有效预约」「买家仅见
   ON_SALE/RESERVED/SOLD」）直接成为实现规约。
2. **分层规约先行**：按 UML 分层先写头文件（类声明 + 方法签名 + 中文规约注释，
   即「存根+规约」），人工确认接口后再写 .cpp 实现。
   头文件注释中标注对应 REQ 编号与设计假设编号，便于回溯。
3. **小步编译**：每完成一层立即 `g++ -fsyntax-only` 语法检查，
   再进入下一层；全部完成后 CMake+Ninja 整体构建。
4. **测试驱动验证**：AI 生成 32 组单元/集成测试（内存 SQLite + FakeClock
   时间注入），用测试失败信号定位实现缺陷，而非人工逐行空想。
5. **风格闭环**：cpplint（Google C++ 风格）全量扫描 → 按告警类别修复 → 复扫至 0 告警。

## 二、AI 承担的工作

| 工作 | 说明 |
|---|---|
| 功能性代码生成 | 43 个源文件约 7700 行：实体/枚举/双状态机、SQLite 封装与建表、5 组仓储、9 个服务、调度器、组合根、CLI |
| 基础设施自实现 | SHA-256（对照 FIPS 180-4 标准向量测试）、civil↔days 历法换算（Howard Hinnant 算法）、金额分单位解析格式化 |
| 单元测试设计 | 32 组 442 断言：标准向量、状态机合法/非法迁移、事务回滚、登录锁定、并发确认排他、滚动 24h 取消限制、各超时扫描幂等、纠纷两种裁决、处罚到期恢复等 |
| LLM 模拟用户测试 | 编写 CLI 端到端演示脚本（docs/demo-script.txt），模拟管理员/卖家/买家三角色完整业务闭环 + 纠纷分支，管道执行并核对输出 |
| 代码风格检查 | cpplint 147 条告警 → 分类修复（版权头/命名空间缩进/IWYU/long long→int64_t+PRId64）→ 0 告警 |
| 构建排障 | 定位 MinGW Makefiles 在中文路径下的 GBK 编码故障，改用 Ninja 生成器 |

## 三、AI 生成不符合预期的实例与处理（报告重点素材）

以下均为真实发生、有编译/测试输出佐证的问题：

1. **幻觉接口**：AI 在 ProductService::ListForReview 中调用了不存在的
   `ProductRepository::ListByStatus`（编译错误）。
   处理：人工读回头文件确认真实接口，改用已有的
   `FindByCriteria(criteria, allowed_statuses, own_seller_id)` 组合实现。
   教训：AI 会「顺手」发明接口；跨文件调用必须以头文件为准核对。
2. **版本号提前递增 bug**：ProductService::Update 在调用状态机 Transition
   之前执行 `p.version += 1`，而 Transition 内守卫更新以该值为 expected_version，
   与库中实际版本差 1 → 恒 kConflict。测试「关键信息修改重审」「下架级联取消」
   失败暴露。处理：重构为「有迁移则版本号由 Transition 负责，无迁移才手动 +1」。
   教训：乐观锁版本号的递增职责必须单点归属。
3. **测试宏形参污染**：`#define CHECK_ERR(expr, code)` 展开时把成员访问
   `.status.code` 中的 `code` 一并替换，编译报
   `'enum class se::ErrorCode::kInvalidInput' is not a member of 'se::Status'`。
   处理：形参改名 expected；又因 Status 与 Result<T> 两种返回类型并存，
   补 ErrCode() 重载统一取码。
4. **测试预期与实现语义分歧**：登录锁定测试预期前 5 次失败都返回
   kInvalidInput，实现是第 5 次当次即返回 kLocked（符合 REQ-002）。
   处理：人工判断实现语义正确，修改测试预期而非迁就测试改实现。
   同类：重复纠纷返回 kStateInvalid（状态校验拦截）而非 kDuplicate，
   确认语义合理后修测试。
5. **字段名漂移**：Notification 实体字段 is_read 被 AI 写成 n.read（3 处）；
   枚举 kBan7d 被写成 kBan7D。处理：以 entities.h/common.h 定义为唯一事实源，
   全局搜索核对后修正。
6. **空结果集误读**：FindByCriteria 的 Step 循环把 kDone 当首行读。
   处理：改为标准 `auto r = s.Step(); while (r == kRow)` 模式。
7. **环境类失败**：MinGW Makefiles 生成的 Makefile 把中文路径按 GBK 解读
   （`杞欢宸ョ▼` 乱码），cmake_check_build_system 失败。
   处理：换 Ninja 生成器（走宽字符 API），一次通过。
8. **段错误定位**：首轮测试在「48h提醒与7天移交」组段错误（exit 139）。
   处理：先修已知的预约创建版本校验缺陷（expected_version=0 被当真实版本
   严格比较），重跑后段错误随之消失——根因是失败级联导致后续断言访问
   未初始化数据。教训：先修确定性错误再查内存错误。

## 四、人工判断与决策（AI 之外本人负责的部分）

- 技术栈决策：C++17 + SQLite + CLI（不做 GUI），MinGW/CMake/Ninja 工具链。
- 分层与命名空间规划、头文件规约的确认。
- 设计假设拍板：发布限制 7 天、在售改关键信息下架重审、下架重上架免审条件、
  交易 CANCELLED 终态、expected_version=0 跳过校验语义。
- 每处 AI 修正的取舍判断（改实现还是改测试，见第三节 4/8 条）。
- 代码逐行审阅（lab3-ai-draft → lab3-final 双 tag 流程）。

## 五、参考文献

1. Google C++ Style Guide. https://google.github.io/styleguide/cppguide.html
2. cpplint（Google 风格静态检查工具）. https://github.com/cpplint/cpplint
3. SQLite Amalgamation 3.46.1. https://sqlite.org/2024/sqlite-amalgamation-3460100.zip
4. FIPS 180-4, Secure Hash Standard (SHA-256). NIST, 2015.
5. Howard Hinnant, chrono-Compatible Low-Level Date Algorithms.
   https://howardhinnant.github.io/date_algorithms.html
6. PlantUML（实验二 UML 源）. https://plantuml.com/
7. 实验二设计文档与 UML（本仓库 UML/ 目录，组件图已按 CLI 架构修订）。
