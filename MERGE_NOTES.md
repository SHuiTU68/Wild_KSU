# Wild_KSU × KernelSU-Next v3.4.2 合并说明

本仓库以 **KernelSU-Next v3.4.2（4c706b59）** 为上游基线，重新接续 `SHuiTU68/Wild_KSU`
的 `canary` 分支，在保留 Wild KSU 管理器特色的前提下跟进上游内核 / 用户态改动。

## 分支模型

```
base      KernelSU-Next v3.1.0 (4855fa3a)   # 合并基（Wild canary 当年 fork 的版本）
wild      Wild_KSU canary (cdc086f5)        # 原管理器侧快照
upstream  KernelSU-Next v3.4.2 (4c706b59)   # 本轮跟进的上游
          ↑ merge commit = 本分支起点
```

## 内核（kernel/）

**结构完全采用上游 v3.4.2**（新的 `core/ hook/ infra/ policy/ runtime/ selinux/ supercall/`
目录划分）。原因：上游把旧的 `ksu.c/ksud.c/selinux.c` 单体结构整体重构，Wild 侧的历史修改
无法逐行保留；Wild 在内核里的真正差异只有「管理器签名白名单」和「susfs 拼装位」，前者已重做，
后者上游已改为独立 LKM（`kernel/susfs/`），不再由 KSU 直接编译。

保留 / 新增的内核特性：

- **多管理器签名白名单**：新增 `kernel/manager_hash.h`，`is_manager_apk()` 逐条比对
  Wild 管理器、weishu、5ec1cff、rsuntk、KOWX712、KernelSU-Next、pershoot 以及本次新签名
  密钥的证书长度 + SHA-256，使老 Wild 管理器与新构建的管理器都能获得 root 授权。
- **kprobes 重定向后端（保留 Wild 的 hook 风格）**：
  - 默认仍是上游的 `sys_enter` tracepoint 重定向（`hook/syscall_hook_manager.c`）。
  - 新增 `hook/syscall_redirect_kprobes.c` + `CONFIG_KSU_HOOK_KPROBES`：在 arm64 的
    `invoke_syscall()` 上挂 kprobe，pre-handler 只把当前 `pt_regs` 的 syscall 号改写成
    dispatcher 槽位，真正的 hook 主体仍在正常系统调用上下文里经统一 dispatcher 执行——
    不模拟被跳过的指令，也不需要在 probe 上下文里跑业务逻辑。
  - 两种方式共用同一个 dispatcher 槽与 `ksu_register_syscall_hook()` 路由表，
    **built-in（内置内核）与 LKM 两种形态都可用**；kprobe 注册失败（例如内核没有
    `invoke_syscall`，多见于 5.15 及更早）时自动回退 tracepoint。
  - `get_hook_mode` 现在上报实际生效的后端（`Kprobes` / `Tracepoint`），而不是按编译宏猜。
- Kbuild 管理器签名默认值改回 Wild 的 `0x381 / 52d52d8c…`，同时兼容上游
  `KSU_NEXT_MANAGER_SIZE/HASH` 变量名。

## 用户态（userspace/ksud、ksuinit）

以上游 v3.4.2 为准，重新嫁接 Wild 特性：

- `magica`（adb root 后延迟加载）保留并适配上游 CLI：`late-load --magica <port>`，
  resetprop 改用 ksud 自带的 multicall 入口（上游已移除独立 resetprop 二进制）。
- `late_load.rs`、`boot_patch`、`assets`、`module`、`sepolicy` 等以新版上游实现为基线。
- `scripts/update_binary.sh` 保留 Wild 的结构与品牌，但去掉了上游已删除的
  `--magiskboot` 等旧参数。
- `scripts/ksunextbot.py` 恢复（Wild 侧曾删除，上游仍在使用）。

## 管理器（manager/）

- 应用仍为 `com.rifsxd.ksunext`，品牌与包名走 Wild 侧；Wild 独有界面（模块仓库浏览器、
  Monet 启动图标、主题取色、信息卡片、问题反馈卡片、设置备份、模糊对话框等）保留。
- 冲突界面（Home / Install / MainActivity / Settings / Module / Customization / KsuCli）
  以上游新版为骨架再回填 Wild 组件。

## 签名

详见 `work/signing/SIGNING.md`（keystore、别名、密码、证书 SHA-256 与 CI secrets 配置）。
内核 `manager_hash.h` 已登记新证书：`size 0x0589 / sha256 9864dcbd…598a`。

## 已知问题 / 后续

1. 本环境没有 Android NDK / gradle / cargo ndk，`cargo ndk check/clippy`、`./gradlew`
   都无法执行；内核代码只做了人工与括号/宏配平检查，**必须在 CI 上过一遍编译**。
2. `userspace/ksud/Cargo.lock` 仍是上游版本，缺少 Wild 回填的 `adb_client` 依赖；
   下次构建会重新解析（未使用 `--locked`），建议顺手 `cargo update -p adb_client`。
3. `build-manager.yml` 使用 Wild 的发布流水线（双 APK：Normal / Spoofed + Telegram 通知），
   依赖 secrets `KEYSTORE / KEYSTORE_PASSWORD / KEY_ALIAS / KEY_PASSWORD /
   TELEGRAM_BOT_TOKEN / TELEGRAM_WILD_KSU_CI / TELEGRAM_USER_ID`。
4. `build-lkm.yml` / `release.yml` 采用上游版本（`ddk-lkm-ksu.yml` / `ddk-lkm-susfs.yml`
   新的矩阵与 android17-6.18 KMI）。
