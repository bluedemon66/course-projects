# 南京大学计算机课程项目

这里汇总三门计算机专业课的项目代码，按课程分目录。Python 项目集中在 SICP，C 项目集中在计算机系统基础和操作系统原理两门课。

| 目录 | 课程 | 内容 |
| --- | --- | --- |
| [`sicp/`](sicp/) | 计算机程序的构造和解释（SICP） | Hog 骰子游戏、Cats 打字与纠错、Ants 塔防模拟、Scheme 解释器 |
| [`ics/`](ics/) | 计算机系统基础（ICS） | NEMU 指令集模拟器、Abstract Machine、Nanos-lite、Navy-apps 教学项目快照 |
| [`operating-systems/`](operating-systems/) | 操作系统原理（2026 春） | 进程树、系统调用统计、内存分配、HTTP 服务、文件恢复等 C 语言实验 |

## 计算机程序的构造和解释

| 项目 | 阅读入口 | 内容 |
| --- | --- | --- |
| [Hog](sicp/hog/) | [`hog.py`](sicp/hog/hog.py) | 骰子游戏模拟与决策策略 |
| [Cats](sicp/cats/) | [`cats.py`](sicp/cats/cats.py) | 输入准确率、速度统计和拼写纠错 |
| [Ants](sicp/ants/) | [`ants.py`](sicp/ants/ants.py) | 面向对象的塔防模拟，包括角色行为和容器组合 |
| [Scheme](sicp/scheme/) | [`scheme_eval_apply.py`](sicp/scheme/scheme_eval_apply.py)、[`scheme_classes.py`](sicp/scheme/scheme_classes.py) | 表达式求值、过程应用与环境绑定 |

项目在课程提供的 Python 框架上完成。阅读 Ants 可直接从 `ants.py` 开始，运行其网页界面另需安装 Flask 和 Flask-SocketIO。[南京大学 SICP 课程主页](https://sicp.pascal-lab.net/2024/)

## 计算机系统基础

| 项目 | 内容 |
| --- | --- |
| [`nemu/`](ics/nemu/) | 教学指令集模拟器，含 RISC-V 指令、表达式求值、监视点和差分测试相关模块 |
| [`abstract-machine/`](ics/abstract-machine/) | 运行时与平台抽象，含 klib 和各平台构建配置 |
| [`nanos-lite/`](ics/nanos-lite/) | 教学系统，含 ELF 加载、文件接口与系统调用 |
| [`navy-apps/`](ics/navy-apps/) | 用户态应用、测试和图形等支持库 |

从 [NEMU 调试器](ics/nemu/src/monitor/sdb/)和 [RISC-V 实现](ics/nemu/src/isa/riscv32/)可以开始阅读。目录保留课程框架、实验代码与已有版权声明。[南京大学 ICS 实验主页](https://nju-projectn.github.io/ics-pa-gitbook/)

## 操作系统原理

| 项目 | 内容 |
| --- | --- |
| [`labyrinth/`](operating-systems/labyrinth/) | 迷宫程序与终端交互 |
| [`pstree/`](operating-systems/pstree/) | 从 Linux `/proc` 读取进程信息并展示树形关系 |
| [`sperf/`](operating-systems/sperf/) | 运行程序并统计系统调用耗时 |
| [`crepl/`](operating-systems/crepl/) | C 语言交互式求值实验 |
| [`mymalloc/`](operating-systems/mymalloc/) | 内存分配与回收实验 |
| [`gpt/`](operating-systems/gpt/) | C 语言推理程序与并行计算实验 |
| [`httpd/`](operating-systems/httpd/) | 简化 HTTP 服务端与请求处理 |
| [`fsrecov/`](operating-systems/fsrecov/) | FAT32 镜像分析与文件恢复 |
| [`libkvdb/`](operating-systems/libkvdb/) | 持久化键值存储实验 |

每项实验放在自己的子目录中，课程共用的构建配置和测试支持位于 [`oslab.mk`](operating-systems/oslab.mk) 和 [`testkit/`](operating-systems/testkit/)。在 Linux 中进入一个实验目录后可执行 `make all`。[南京大学操作系统原理课程主页](https://jyywiki.cn/OS/2026/)

P.S. 这是一份课程工作稿归档。源码混有课程框架和实验实现，原有版权声明各自适用。九个操作系统实验中，八个在 Kali Linux 上通过 `make all`，`mymalloc` 的旧并发测试仍引用当前实现中不存在的 `malloc_count`。`gpt` 运行时需要另备模型权重文件。Scheme 解释器保留原有求值器工作稿，启用的尾调用包装器在求值整数时会报错。课程评测成绩以原提交记录为准。
