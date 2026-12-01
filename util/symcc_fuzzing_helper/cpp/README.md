# C++17 fuzzing helper

独立的 C++17 版本，与上级目录中的 Rust 版本并存。可执行文件名为
`symcc_fuzzing_helper_cpp`，不会替换原程序、CLion 配置或已有 fuzzing 数据。
当前实现面向 Linux（使用 POSIX 进程接口和 `pipe2`）。

## 构建和运行

不依赖 LLVM/Z3 开发包，独立构建：

```bash
cmake -S util/symcc_fuzzing_helper/cpp -B build-helper-cpp -DCMAKE_BUILD_TYPE=Debug
cmake --build build-helper-cpp
```

也可给项目原有 CMake 配置增加 `-DBUILD_FUZZING_HELPER_CPP=ON`，然后构建
`symcc_fuzzing_helper_cpp` 目标。该选项默认关闭。安装使用 `cmake --install`，
Rust 版的 `cargo install` 流程不变。

```bash
./build-helper-cpp/symcc_fuzzing_helper_cpp \
  -o /absolute/path/to/afl_out -a afl-secondary -n symcc-cpp-test -j 4 -v \
  -- /absolute/path/to/symcc-tcpdump -e -r @@
```

请使用新的实例名称，不要复用已有 Rust 实例目录。CLion 可增加一个 CMake
Application 配置指向新目标，保持现有 helper 的参数和工作目录，另取实例名。
两个 AFL Shell 配置无需修改；原 Cargo 配置保留。

## 协调器与并行执行

`-j N`、`--jobs N` 或 `--jobs=N` 指定并行 worker 数量，默认 `1`。
初始 corpus 交给 AFL。worker0 负责与 AFL 交互，按原生 helper 的优先级从 AFL
实例的 `queue/` 选取尚未处理的输入，使用原生 QSYM 求解策略（不遵循深度区间限制），
实例目录中的 `bitmap` 保存它的运行时剪枝状态。存在深度 worker（`N > 1`）时，
worker0 运行时直接给生成的每个新输入附带决策深度 `depth`（具体化或乐观求解记为
`0`）。AFL 队列暂时为空时，helper 监听新文件，并每 5 秒重新扫描一次。

其余 `N - 1` 个深度 worker 使用本分支的 QSYM runtime 和编译器插桩。worker0 将
验证合格的正 `depth` 候选放入共享队列（`depth == 0` 的乐观求解/具体化结果仍正常发布至
`queue/` 供 AFL 消费，但不再交给深度 worker 从头全路径重求）；空闲的深度 worker
优先从共享队列领取 `depth` 最小的输入，并按该 `depth` 限定自身探索范围：只在第
`depth + 1` 个及之后的符号决策处尝试翻转。可用 `--max-depth U` 指定深度 worker 的
闭上界。每个深度 worker 保留最多 2 个最深子任务继续本地深潜，其余较浅子任务回流至共享
队列供空闲 worker 并行分担；当同一子树连续无覆盖收益或超时达到阈值时自动熔断。
配置 `-j 1` 时只有 worker0。

深度 worker 通过 `SYMCC_DEPTH_BITMAP` 共享映射分支位图：前 `d` 层仅在本地累积命中计数
与上下文，不污染共享位图；进入翻转区间后基于共享位图与 `DependencyForest + RangeSet`
精确依赖切片求解，并对单次 Z3 查询超时与单轮累计求解预算设上限以优雅早停。
在允许翻转的区间内，worker 尝试第一个符号决策、共享位图判为值得求解的决策，以及
按输入内容和决策位置确定性抽取的约 1/32 其余决策。

每份候选均由 AFL 目标的 `afl-showmap` 验证一次。helper 合并一张全局位图，
将正常且新增覆盖的样本发布到 AFL 同步目录，供符号调度复用同一判定结果。
新增崩溃轨迹的样本去重后保存到 `crashes/` 和 `queue/`（重复崩溃直接过滤）；回放超时的样本跳过。
当一个父输入的整批候选都没有新增覆盖且中性探针命中率未低于阈值时，最多选择一个优先最小正
`depth` 且可继续翻转的候选作为临时任务。这个任务的后代必须增加覆盖才可继续。可用
`--prune-no-coverage` 关闭临时任务。

候选的 `depth` 直接由 runtime 在生成文件时标注（worker0 输出
`<seq>-depth-<d>`，深度 worker 输出 `depth-<d>`），无需额外的回放核验进程。
单 worker 流程只执行原生求解和覆盖验证。

收到 SIGINT（Ctrl+C）或 SIGTERM 时，协调器停止分配任务，终止各次执行的进程组，
回收进程并清理临时目录，最后写入已完成执行的统计。worker 发生启动、文件或验证
错误时，协调器取消其他任务并以非零退出码报告错误。统计中的执行时间是各 worker
耗时之和，并行运行时可能超过实际经过的时间。不支持续跑，重新启动须另取实例名。

支持 `pidfd_open` 的 Linux 内核使用 pidfd 通知等待子进程退出，避免短时间运行的
`afl-showmap` 每次额外等待一轮 20ms 轮询。等待期间最多每 100ms 检查停止标志，
保留进程组取消与回收；内核或权限不支持 pidfd 时回退到原来的 20ms 轮询。

当前项目的现有 AFL 输出可以直接使用，例如在项目根目录执行：

```bash
./build-helper-cpp/symcc_fuzzing_helper_cpp \
  -o "$PWD/fuzz-run/afl_out" -a afl-secondary -n symcc-cpp-parallel-01 -j 4 -v \
  -- "$PWD/symcc_build/tcpdump/tcpdump" -e -r @@
```

CLion 的现有 C++ helper 配置可增加 `-j 4`，并将 `-n` 改为未使用过的实例名。

## 验证

构建后运行 `ctest --test-dir build-helper-cpp --output-on-failure`。
有 Python 3 时，CTest 注册使用可控目标和 showmap 替身的集成测试。

## 保持的行为

- 读取指定 AFL 实例的 `fuzzer_stats` 和 `queue`，识别 `-Q`。
- 按 `+cov`、`orig:`、更小文件、更大文件名顺序选择未处理输入。
- 仅替换第一个独立 `@@`，支持文件与 stdin 两种输入方式。
- 通过 `timeout -k 5 90` 执行目标，继承环境并设置原有 `SYMCC_*` 变量。
- 使用 `afl-showmap -t 5000 -m none -b -o ...` 验证，按 0/1/2 分类。
- 加载 65536 字节验证位图并按位合并；QSYM 的持久 bitmap 仍由运行时管理。
- 保持共享 queue/crashes/hangs、stats 及样本命名格式。
- 崩溃样本双份保存；showmap 超时样本忽略；SymCC killed 时归档原始输入。
- 队列变化时唤醒，并每 5 秒补充扫描；协调器定期检查是否超过 60 个整数秒并写累计统计。
- 解析最后一条有效 SMT 求解耗时；保持非零退出码不一定算 killed 的原有规则。
- 已有实例目录拒绝续跑；临时目录在正常返回或异常展开时清理。

进程管道同时写 stdin、读 stderr，避免原版先写后读可能导致的死锁。
命令直接通过 argv 执行，不经过 shell。正常日志保留关键结果文字和 Rust 模块名；
日志布局、帮助文字和异常诊断不保证逐字相同。支持 `-v` 和常用 `RUST_LOG`
模块过滤；日志正则使用 C++ ECMAScript 语法，与 Rust 正则的高级语法不完全相同。
非法配置返回明确错误，而非模拟 Rust panic。`fuzzer_stats` 中的命令仍按空白拆分，
保留原版对包含空格的 AFL 目标命令还原能力的限制。

不支持续跑、可变验证位图或自动重试。
