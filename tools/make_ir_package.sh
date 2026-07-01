#!/bin/sh

########################################################################
# IR版パッケージ(hvrdl-<version>.tar.gz)作成スクリプト
########################################################################

print_usage()
{
	echo "usage: make_ir_package.sh <buildroot(without slash)> <version>"
	echo "example: make_ir_package.sh /root/dat0012-hitachi-volume-replication-driver 0.0.1"
}

echo "*** make_ir_package.sh start ***"

# 引数チェック
if [ -z $1 ]; then
	print_usage
	exit
else
	if [ -z $2 ]; then
		print_usage
		exit
	fi
fi

# 実行ユーザがrootでない場合はエラー
# 一般ユーザーでtarコマンドで圧縮するとそのユーザのUIDが記録されてしまい、
# 別マシンで展開した時にファイルの所有者情報が不正となるためrootでの実行が必要
if [ ! $(id -r -u) = 0 ]; then
	echo "Error: please run this script as root."
	exit
fi

# シェルのエラーチェックの有効化
set -eu

# シェル変数の設定
PACKAGEROOT=$1
VERSION=$2
PACKAGE_TMP_DIR=${PACKAGEROOT}/tmp/

# ディレクトリの存在確認
if [ ! -d ${PACKAGEROOT}/hvrd/build/hvrdl ]; then
	echo "Error: ${PACKAGEROOT}/hvrd/build/hvrdl does not exist."
	exit
fi
if [ ! -d ${PACKAGEROOT}/gpl/build/libhvrdl ]; then
	echo "Error: ${PACKAGEROOT}/gpl/build/libhvrdl does not exist."
	exit
fi
if [ ! -d ${PACKAGEROOT}/hvrd/build/command ]; then
	echo "Error: ${PACKAGEROOT}/hvrd/build/command does not exist."
	exit
fi

# 既にスクリプトを実行した痕跡がある場合はエラー出力
if [ -d ${PACKAGE_TMP_DIR} ]; then
	echo "Error: ${PACKAGE_TMP_DIR} exists. Delete ${PACKAGE_TMP_DIR} and try again."
	exit
fi
if [ -f ${PACKAGEROOT}/hvrdl-${VERSION}.tar.gz ]; then
	echo "Error: ${PACKAGEROOT}/hvrdl-${VERSION}.tar.gz exists. Delete ${PACKAGEROOT}/hvrdl-${VERSION}.tar.gz and try again."
	exit
fi


# パッケージ作成作業用ディレクトリ作成
mkdir ${PACKAGE_TMP_DIR}
mkdir ${PACKAGE_TMP_DIR}/hvrdl
mkdir ${PACKAGE_TMP_DIR}/sbin


# パッケージに含めるファイルを作業用ディレクトリにコピー
## ドライバ本体
cp -p ${PACKAGEROOT}/hvrd/build/hvrdl/hvrdl.ko ${PACKAGE_TMP_DIR}/hvrdl
cp -p ${PACKAGEROOT}/gpl/build/libhvrdl/libhvrdl.ko ${PACKAGE_TMP_DIR}/hvrdl

## コマンド群
cp -p ${PACKAGEROOT}/hvrd/build/command/hvrcluster ${PACKAGE_TMP_DIR}/sbin
cp -p ${PACKAGEROOT}/hvrd/build/command/hvrlsvol ${PACKAGE_TMP_DIR}/sbin
cp -p ${PACKAGEROOT}/hvrd/build/command/hvrrepli ${PACKAGE_TMP_DIR}/sbin
cp -p ${PACKAGEROOT}/hvrd/build/command/hvrsetalias ${PACKAGE_TMP_DIR}/sbin

# パッケージ作成
# 絶対パスがアーカイブに含まれるのを防ぐために作業用ディレクトリに移動する
cd ${PACKAGE_TMP_DIR}
tar zcvf ${PACKAGEROOT}/hvrdl-${VERSION}.tar.gz hvrdl sbin

# パッケージの中身の一覧表示
echo "*** check package content ***"
tar ztf ${PACKAGEROOT}/hvrdl-${VERSION}.tar.gz

echo "*** make_ir_package.sh complete ***"
