# 构建环境(Windows / MSYS2)

## 结论先行

**必须用 UCRT64。** 官方 `readme/WindowsBuild.md` 说用 mingw64,并且要装
`mingw-w64-clang-x86_64-gtksourceview4` 和 `mingw-w64-x86_64-qpdf` —— 这两个包在
mingw64 仓库里**都不存在**。

实测各仓库可用性:

| 包 | mingw64 | clang64 | ucrt64 |
|---|---|---|---|
| `gtksourceview4` | ❌ | ✅ 4.8.4-3 | ✅ 4.8.4-3 |
| `qpdf` | ❌ | ✅ 12.4.2-1 | ✅ 12.4.2-1 |

而发行版 1.3.8 的 `bin/` 里同时有 `libgtksourceview-4-0.dll` 和 `libqpdf30.dll`
→ **官方二进制是 UCRT64(或 clang64)构建的,文档已过时。**

不要混用:clang64 与 mingw64 的 C 运行库不同(UCRT vs MSVCRT),交叉链接在 ABI 上不成立。

## 安装步骤(已执行)

```powershell
# 1. MSYS2 基础包(清华源,40.5 MB,tar.xz 免安装)
curl -L -o D:\Temp\msys2-base.tar.xz `
  https://mirrors.tuna.tsinghua.edu.cn/msys2/distrib/msys2-x86_64-latest.tar.xz
tar -xf D:\Temp\msys2-base.tar.xz -C C:\        # 产出 C:\msys64
```

```bash
# 2. 换镜像(注意:这个基础包是「旧式」布局,pacman.conf 只 include 这两个文件)
printf 'Server = https://mirrors.tuna.tsinghua.edu.cn/msys2/mingw/$repo/\n' > /etc/pacman.d/mirrorlist.mingw
printf 'Server = https://mirrors.tuna.tsinghua.edu.cn/msys2/msys/$arch/\n'  > /etc/pacman.d/mirrorlist.msys

# 3. 系统升级
pacman -Su --noconfirm --disable-download-timeout   # 可能要跑两次
```

```bash
# 4. 依赖(UCRT64 前缀)
pacman -S --noconfirm --needed \
  mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja \
  mingw-w64-ucrt-x86_64-imagemagick mingw-w64-ucrt-x86_64-gettext-tools \
  mingw-w64-ucrt-x86_64-gtk3 mingw-w64-ucrt-x86_64-poppler \
  mingw-w64-ucrt-x86_64-libxml2 mingw-w64-ucrt-x86_64-libzip mingw-w64-ucrt-x86_64-librsvg \
  mingw-w64-ucrt-x86_64-libsndfile mingw-w64-ucrt-x86_64-portaudio \
  mingw-w64-ucrt-x86_64-lua mingw-w64-ucrt-x86_64-zlib \
  mingw-w64-ucrt-x86_64-gtksourceview4 mingw-w64-ucrt-x86_64-qpdf \
  patch make git
```

规模参考:下载约 **268 MiB**,落盘约 **1.83 GB**。

## 踩过的坑(重要)

### 坑 1:`pacman-key --refresh-keys` 无限挂起
基础包第一次初始化 keyring 时会触发 `--refresh-keys`,它要连境外 keyserver,在国内网络下挂死
(实测 10 分钟以上无进展)。处置:直接杀掉 `pacman-key`/`gpg` 进程,**不要**再调用
`pacman-key --init/--populate` —— 基础包自带的 `pubring.gpg` 已经够用。

### 坑 2:升级 pacman 自己会「杀死所有 MSYS2 进程」
升级到 `pacman-6.1.0` 时会出现
`To complete this update all MSYS2 processes including this terminal will be closed`,
随后 pacman 主动终止本会话(脚本返回 1)。**这是预期行为**,不是失败。
处置:用重试循环跑,检查 done 标记,并清理残留的 `/var/lib/pacman/db.lck`。

### 坑 3:官方依赖清单里有不存在的包名
- `mingw-w64-x86_64-gettext` → 现在是 `-gettext-tools` / `-gettext-runtime`
- `mingw-w64-x86_64-qpdf` → mingw64 仓库已移除
一个包名写错会导致 **pacman 整笔事务中止**,表现是「什么都没装」,容易误判。

### 坑 4:安装阶段慢,不是网络问题
下载走清华源很快;慢在**解包 1.8 GB 小文件**(GTK3 上千个 DLL),Windows 杀软会逐个扫描。
`aria2c` 之类的下载器对此无效。

## 验证清单

```bash
export PATH=/ucrt64/bin:$PATH
pkg-config --modversion gtk+-3.0 poppler-glib libqpdf gtksourceview-4
gcc --version && cmake --version && ninja --version
```

全部有版本号输出即可进入 `fork/scripts/configure.sh`。
