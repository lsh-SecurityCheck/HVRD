# Hitachi Volume Replication Driver for Linux

# ディレクトリ構造

```
.
├── README.md
├── gpl
│   └── build
│       └── libhvrdl       | libhvrdl.ko - GPLモジュール
│           └── include
├── hvrd
│   └── build
│       ├── command        | コマンド
│       ├── files          | スクリプト、systemdサービス定義ファイル等
│       ├── hvrdl          | ドライバ本体
│       ├── if             | 外部インターフェース(HAモニタ,RASLOG,hsyslog)
│       ├── man            | オンラインマニュアル(man)原稿
│       ├── nls            | NLS
│       └── tools          | スクリプトコマンド等
├── tests                  | テスト用のコード、スクリプト等
└── tools                  | SI用のスクリプト等
```


# ビルド

## 全モジュールビルド(RPMパッケージ生成)

```
make -C hvrd/build
```


### GPLモジュールのみの単体ビルド

```
make -C gpl/build
```