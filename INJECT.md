# WXGate 注入流程（签名工具环境）

> 前提：`probe.dylib` 注入实验已通过——说明你的签名工具可以在主二进制里加 dylib，且服务端仍然接受这个客户端身份。

## 一、先拿到 WXGate.dylib

本机没有 iOS 工具链，dylib 要在云端或 Mac 上编译，二选一。

### 方式 A：GitHub Actions（无需本机环境）

1. 新建仓库，放入：
   ```
   WXGate.c
   Makefile
   control
   .github/workflows/build-deb.yml
   ```
2. Actions → `build-deb` → `Run workflow`；
3. 完成后下载 artifact `wxgate-deb`，里面有：
   ```
   WXGate.dylib            ← 注入用这个
   com.local.wxgate_1.0.0_iphoneos-arm.deb
   ```

### 方式 B：Mac/Linux + Theos

```bash
export THEOS=~/theos
git clone --recursive https://github.com/theos/theos.git $THEOS
git clone https://github.com/theos/sdks.git ~/sdks
cd tweak && make package
# dylib 在 .theos/obj/.../WXGate.dylib
```

## 二、注入

用你签名工具里的「注入 dylib / 添加插件」：

1. 导入现在**能正常验证通过**的那份 IPA（原样，别动 Info.plist、bundle id、entitlements）；
2. 注入 `WXGate.dylib`；
3. 签名、安装。

不同工具的叫法：

| 工具 | 入口 |
|---|---|
| 轻松签 / 全能签 | 编辑 IPA → 注入 → 选择 dylib |
| Sideloadly | 勾选 tweak 注入，把 dylib 放对应目录 |
| Esign | 签名 → 注入 dylib |

注入后，工具会自动：
- 在主二进制加一条 `LC_LOAD_DYLIB`；
- 把 dylib 放到 `Frameworks/`；
- 重新签名整个 App。

## 三、验证是否生效

装好后打开微信：

| 现象 | 说明 |
|---|---|
| 断网也能进登录页，验证框不出现 | 生效 |
| 验证框还在 | dylib 没加载或类名没命中，看下一步 |
| 启动闪退 | dylib 架构/版本不匹配，或注入破坏了加载命令 |

日志（用 Xcode 的 Devices、或 idevicesyslog）应出现：

```
[WXGate] activation model patched
[WXGate] blocked verify alert
[WXGate] local offline authorization completed
```

## 四、WXGate 做了什么

`WXGate.c` 运行时做的事：

1. `-[UIViewController presentViewController:animated:completion:]` 里，被弹出的 `UIAlertController` 标题/正文命中「验证 / 授权 / 激活 / 微应用 / 邀请码」→ 不显示，直接走 completion；
2. 找 ivar 含 `_activated` + `_endTime` 的授权模型类，`activated` 恒 YES；
3. 找含 `completeOfflineAuthorizationSuccess` 的授权页，`viewDidLoad` 后直接调用它（本地成功）；
4. 越狱/调试检测方法（`jailbreak|isDebug|antiDebug`）返回 NO。

它**不改 Lottie、不改主二进制原有代码、不动签名**，只改内存，服务端看到的仍是原始身份。

## 五、已知限制

- 它压的是**验证界面**与**授权状态**，不改服务端判定；联网时仍会正常走一次真实校验；
- 如果断网时插件在“按钮无响应”层面硬拦（不是弹窗拦），需要再补 hook，把当时的界面截图发我；
- 与插件版本强相关：上线前先在 8.0.81 上验证，换 8.0.62 要重新确认类名。