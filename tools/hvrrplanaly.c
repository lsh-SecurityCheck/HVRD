#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <string.h>


#define HVR_MAX_PART_PER_DEV		8	/* 1デバイスに作成可能な擬似デバイス用パーティション数 *//*P1010126*/
#define HVR_MAX_REPLI_DEVICENAME_MNG	32	/* レプリケーション用擬似デバイス名称の最大長 */
#define HVR_MAX_HOSTNAME_MNG		32	/* ホスト名の最大長*/
#define HVR_MAX_VOLUME_ID_MNG		64	/* ボリュームID長*/
#define HVR_RPL_EYECATCH_LEN		64	/* 管理領域共通部アイキャッチの長さ */
#define HVR_VERS_LEN			12	/* バージョン名の長さ */
#define HVR_MAX_CONNECTION		4	/* HVRクラスタの最大接続ホスト数 */
#define HVR_RPL_MAX_DEV			2	/* レプリケーション用擬似デバイスを構成するデバイス数 */
#define HVR_SECTOR_1MB			2048	/* 1MB辺りのセクタ数 */					/*P1020720*/
#define HVR_ROUND_UP(a,b)		(((a) + (b) - 1) & ~((b)-1))					/*P1020720*/

/* レプケーション用擬似デバイスの動作制御オプション */
struct hvr_rpl_control_opt {
	int self_recv;		/* 自己整合性回復機能の有効・無効の状態 */
	int self_recv_sz;	/* dirtyレコードにdirty部位をとして記録する容量の上限[MB] */
	int diff_sync;		/* 差分同期機能の有効・無効の状態 */
	int diff_thold;		/* 差分同期機能が有効な時に差分ビットマップ領域への
				 * 不一致部位の記録を打ち切る閾値
				 */
	int auto_online;	/* 自動オンライン機能の有効・無効の状態 */
	int cfg_on_replica;	/* 複製先ミラー構成機能の有効・無効の状態 */
	char reserve[16];	/* リザーブ領域 */
};

/* レプリケーションを構成するEBSが接続しているホスト名＋VOL_ID */
struct hvr_rpl_host_vol_name {
	char host_name[HVR_MAX_HOSTNAME_MNG];
				/* ホスト名
				 * ホスト名の有効長はHVR_MAX_HOSTNAMEだが
				 * 将来の予備も含めて32バイト、分確保する
				 */
	char vol_id[HVR_MAX_VOLUME_ID_MNG];
				/* レプリケーション用擬似デバイスを構成する
				 * EBSのボリュームID(NVMe Identifyコマンド、
				 * CNS=1h[Controller data structure]で応答
				 * されるSerial Numberの値。
				 * ボリュームIDの最大長はHVR_MAX_VOLUME_IDで
				 * 定義されているが、将来の予備も含めて64バイト分、確保する
				 */
	int partition;
};

/* レプリケーション用管理テーブル共通ヘッダブロック */
struct hvr_rplmng_header {
	char identifier1[HVR_RPL_EYECATCH_LEN];	/* アイキャッチ1 */
	int mng_version;			/* 管理領域のバージョン */
	char version[HVR_VERS_LEN];		/* この管理テーブルを作成したhvrdのバージョン */
	int table_sector;			/* 管理テーブル長（セクタ単位）*/
	char reserve1[172];			/* リザーブ領域1 */
	char identifier2[HVR_RPL_EYECATCH_LEN];	/* アイキャッチ2 */
	char reserve2[192];			/* リザーブ領域2 */
};

/* レプリケーション用管理テーブル構成情報ブロック */
struct hvr_rplmng_config {
	char rpl_name[HVR_MAX_REPLI_DEVICENAME_MNG];
				/* レプリケーション用擬似デバイスのデバイスファイル名
				 * 擬似デバイス名の有効長はHVR_MAX_REPLI_DEVICENAMEだが
				 * 将来の予備も含めて32バイト分、確保する
				 */
	struct hvr_rpl_host_vol_name host_vol_name[HVR_MAX_CONNECTION];
				/* レプリケーション用擬似デバイスを
				 * 構成するEBSのホスト名とボリュームID
				 */
	struct hvr_rpl_control_opt control_opt;
				/* レプリケーション用擬似デバイスの動作制御オプション */
	int device_or_partition;
				/* 擬似デバイスをデバイス全体で構成するか、
				 * パーティションで構成するかを意味する
				 * 0:無効(enable済ならあり得ない、不整値)
				 * 1:デバイス全体で擬似デバイスを構成
				 * 2:パーティション毎に擬似デバイスを構成
				 */
	short part_no_tbl[HVR_MAX_PART_PER_DEV];
				/* 0:無効,  1～128:パーティション番号 */
	char reserve[20];	/* リザーブ領域 */
};

/* レプリケーション用管理テーブル状態情報ブロック */
struct hvr_rplmng_state {
	unsigned int seqno;		/* 更新時のシーケンス番号 */
	char reserve1[4];		/* リザーブ領域1 */
	struct timeval update_time;	/* 更新時刻 */
	int rpl_status;			/* レプリケーション用擬似デバイスの状態 */
	int real_dev_status[HVR_RPL_MAX_DEV];	/* レプリケーションを構成するEBSの状態 */
	int rpl_id;			/* レプリケーションID。この管理テーブルが作成されているEBSのID */
	int nocopy_create_flag;		/* 同期コピー無しでcreateオペレーションを行ったか否かを判定するフラグ。 */
	int all_data_unmatch_flag;	/* レプリケーション用擬似デバイスが全面不一致であるか否かを判定するフラグ。 */
	char reserve2[464];		/* リザーブ領域2 */
};

/* レプリケーション用管理テーブルを示す構造体 */
struct hvr_rplmng {
	struct hvr_rplmng_header header_blk;	/* 共通ヘッダブロック */
	struct hvr_rplmng_config config_blk;	/* 構成情報ブロック */
	struct hvr_rplmng_state state_blk;	/* 状態情報ブロック */
};

/* dirty領域の個々のdirtyレコード */
struct hvr_dirty_record {
	unsigned char lba[6];		/* dirty部位の開始位置（LBA。単位は128KB) */
	unsigned char length[2];	/* dirty領域の長さ（単位は128KB) */
};

#define HVR_DIRTY_RECORD_NUM 63
/* dirty領域 */
struct hvr_dirty_record_area {
	unsigned int seqno;		/* 更新時のシーケンス番号 */
	unsigned short record_num;	/* dirtyレコード領域内の有効な(使用している)dirtyレコードの数 */
	char reserve[2];		/* リザーブ領域 */
	struct hvr_dirty_record dirty_record[HVR_DIRTY_RECORD_NUM];
					/* dirty部位の情報を管理するレコード(単位は128KB) */
};

/* 差分ビットマップ領域 */
struct hvr_mrmng_bitmap_area {
	unsigned char bitmap_area[512*1024];	/* 差分ビットマップ領域 */
};

/* レプリケーション用管理領域の全体を示す構造体 */
struct hvr_rplmng_area_all {
	struct hvr_rplmng rplmng[2];
	struct hvr_dirty_record_area dirty_area;
	char reserved[761 * 512];
	struct hvr_mrmng_bitmap_area bitmap;
};

/*P1020720 begin*/
char str_rpl_stat[3][8] = {
	"STALE",
	"SYNC",
	"SYNCING"
};

char str_real_dev[3][8] = {
	"NONE",
	"SYNC",
	"STALE"
};

char str_dev_or_part[3][10] = {
	"NONE",
	"DEVICE",
	"PARTITION"
};
/*P1020720 end*/

void prt_hdr(
	struct hvr_rplmng_header	*buff,
	char			        *hdr)
{
	printf("%s\n", hdr);

	printf("identifier1  : %s\n",buff->identifier1);
	printf("mng_version  : %d\n",buff->mng_version);
	printf("version      : %s\n",buff->version);
	printf("table_sector : %d\n",buff->table_sector);
	printf("identifier2  : %s\n",buff->identifier2);
	return;
}

void prt_cf(
	struct hvr_rplmng_config	*buff,
	char				*hdr)
{
        int i;

	printf("%s\n",hdr);

	// // snprintf(pbuf,HSDRVL_MAX_DEVNAME,"%s",buff->mirror_default_name);
	// // pbuf[HSDRVL_MAX_DEVNAME] = '\0';
	// printf("mirror_default_name : %s\n",pbuf);

	printf("rpl_name      : %s\n",buff->rpl_name);
        printf("dev_or_part   : %d(%s)\n", buff->device_or_partition, str_dev_or_part[buff->device_or_partition]);	/*P1020720*/
        for (i=0; i < 4; i++) {
	        printf("host[%d]      : %s\n", i, buff->host_vol_name[i].host_name);
	        printf("vol_id[%d]    : %s\n", i, buff->host_vol_name[i].vol_id);
	        printf("parttion[%d]  : %d\n", i, buff->host_vol_name[i].partition);
	}
        for (i=0; i < 8; i++) {
	        printf("partno[%d]    : %d\n", i, buff->part_no_tbl[i]);
        }

	printf("self_recv       : %d\n",buff->control_opt.self_recv);
	printf("self_recv_sz    : %d\n",buff->control_opt.self_recv_sz);
	printf("diff_sync       : %d\n",buff->control_opt.diff_sync);
	printf("diff_thold      : %d\n",buff->control_opt.diff_thold);
	printf("auto_online     : %d\n",buff->control_opt.auto_online);
	printf("cfg_on_replica  : %d\n",buff->control_opt.cfg_on_replica);

	return;
}


void prt_st(
	struct hvr_rplmng_state	*buff,
	char		   *hdr)
{
	int t1;
	int t2;


	memcpy(&t1,&(buff->update_time.tv_sec),4);
	memcpy(&t2,&(buff->update_time.tv_usec),4);


	printf("%s\n",hdr);


	printf("seqno                 : %d\n",buff->seqno);
	/*printf("update_timer       : %8x sec, %8x usec\n",buff->update_time.tv_sec,buff->update_time.tv_usec);*/
	printf("update_timer          : %d sec, %d usec\n",t1,t2);
	printf("rpl_status            : %d(%s)\n",buff->rpl_status,str_rpl_stat[buff->rpl_status]);			/*P1020720*/
	printf("real_dev_status[0]    : %d(%s)\n",buff->real_dev_status[0], str_real_dev[buff->real_dev_status[0]]);	/*P1020720*/
	printf("real_dev_status[1]    : %d(%s)\n",buff->real_dev_status[1], str_real_dev[buff->real_dev_status[1]]);	/*P1020720*/
	printf("rpl_id                : %d\n",buff->rpl_id);
	// printf("ioperm                : %s\n",iop_st);
	printf("nocopy_create_flag    : %d\n",buff->nocopy_create_flag);
	printf("all_data_unmatch_flag : %d\n",buff->all_data_unmatch_flag);
	return;
}



void hsd_print_hsdrvl_mrmng(
	void	*p_arg)		/* 出力するミラーリング管理テーブルのポインタ */
{
	char	*p;
	struct hvr_rplmng_header	*hdr;
	struct hvr_rplmng_config	*cf;
	struct hvr_rplmng_state	*st;


	p = p_arg;

	printf("******************************************\n");

	/* A面-共通ヘッダの出力 */
	hdr = (struct hvr_rplmng_header *) p;
	prt_hdr(hdr, "**** A-header **********");
	p += sizeof(struct hvr_rplmng_header);

	/* A面-構成情報の出力 */
	cf = (struct hvr_rplmng_config *) p;
	prt_cf(cf, "**** A-config **********");
	p += sizeof(struct hvr_rplmng_config);

	/* A面-状態情報の出力 */
	st = (struct hvr_rplmng_state *) p;
	prt_st(st, "**** A-status **********");
	p += sizeof(struct hvr_rplmng_state);

	/* B面-共通ヘッダの出力 */
	hdr = (struct hvr_rplmng_header *) p;
	prt_hdr(hdr, "**** B-header **********");
	p += sizeof(struct hvr_rplmng_header);

	/* B面-構成情報の出力 */
	cf = (struct hvr_rplmng_config *) p;
	prt_cf(cf, "**** B-config **********");
	p += sizeof(struct hvr_rplmng_config);

	/* B面-状態情報の出力 */
	st = (struct hvr_rplmng_state *) p;
	prt_st(st, "**** B-status **********");
	p += sizeof(struct hvr_rplmng_state);

	printf("******************************************\n");

	return;
}

/*# ****************************************************************************
領域がAll0か確認する。

返り値
 1: All 0
 0: All 0でない。

特記事項
 なし
*******************************************************************************/
int is_zeros(char *buffer, size_t size)
{
	size_t i;
	for (i=0; i < size; i++) {
		if (buffer[i] != 0) {
			return 0;
		}
	}
	return 1;
}

/*# ****************************************************************************
変数vernameの内容buf(sizeバイト)を16進表示する。

返り値
 0:	成功 
 
ロック
 必須条件: 無し
 確保解放: 無し
 確保のみ: 無し
 解放のみ: 無し
 
特記事項
 無し

*******************************************************************************/
int hvr_print_dump(
	char *varname, 
	void *buf, 
	int size)
{
	int		i;
	unsigned char	*cbuf;


	cbuf = (unsigned char *)buf;
	printf("%s =", varname);

	for (i = 0 ; i < size; i++) {
		if (i % 4 == 0) { 
			printf(" %02x", cbuf[i]);
		} else {
			printf("%02x", cbuf[i]);
		}
	}
	printf("  ");

	return (0);
}



/*# ****************************************************************************
dirtyレコードの内容を標準出力に出力する。

返り値
 なし

ロック
 必須条件:	なし
 確保解放:	なし
 確保のみ:	なし
 解放のみ:	なし

特記事項
 なし
*******************************************************************************/
void hvr_print_hvr_dirty_record(
	void	*p_arg)
{
	struct hvr_dirty_record	*p;


	p = p_arg;

	hvr_print_dump("lba", &p->lba, sizeof(p->lba));
	hvr_print_dump("len", &p->length, sizeof(p->length));

	return;
}


/*# ****************************************************************************
dirtyレコード領域の内容を標準出力に出力する。

返り値
 なし

ロック
 必須条件:	なし
 確保解放:	なし
 確保のみ:	なし
 解放のみ:	なし

特記事項
 なし
*******************************************************************************/
void prt_dirty(
	struct hvr_dirty_record_area	*buf,
	char				*hdr)
{
	int	i;
	int	blocks;
	int	total_blocks;


	total_blocks = 0;
	printf("%s\n", hdr);

	printf("seqno                   : %u(0x%x)\n",
	    buf->seqno, buf->seqno);
	printf("record_num              : %u(0x%x)\n",
	    buf->record_num, buf->record_num);
	
	if (is_zeros((char *)buf, sizeof(struct hvr_dirty_record_area))) {
		printf("--This area is all zeros.\n");
		return;
	}

	for (i = 0; i < buf->record_num; i++) {
		blocks  = (int)(buf->dirty_record[i].length[0] & 0xff) << 8;
		blocks += (int)(buf->dirty_record[i].length[1] & 0xff);
		total_blocks += blocks;
	}
	printf("--Total dirty size=%dKB,%.2fMB (blocks=%d[1block=128KB])\n",
		 total_blocks * 128,
		 (total_blocks * 128)/1024.0,
		 total_blocks);

	for (i = 0; i < HVR_DIRTY_RECORD_NUM; i++) {
		printf("dirty_record[%02d]: ", i);
		hvr_print_hvr_dirty_record(&(buf->dirty_record[i]));
		if (i >= buf->record_num) {
			printf(" [Unused]");
		}
		printf("\n");
	}

	return;
}

/*# ****************************************************************************
差分bitmap領域の内容を標準出力に出力する。

返り値
 なし

ロック
 必須条件:	なし
 確保解放:	なし
 確保のみ:	なし
 解放のみ:	なし

特記事項
 なし
*******************************************************************************/
void prt_bitmap(
	struct hvr_mrmng_bitmap_area	*buf,
	char				*hdr)
{
	size_t	i;
	unsigned char	*cbuf;


	cbuf = (unsigned char *) buf;
	printf("%s\n", hdr);

	if (is_zeros((char *)buf, sizeof(struct hvr_mrmng_bitmap_area))) {
		printf("--This area is all zeros.\n");
		return;
	}

	for (i = 0; i < sizeof(buf->bitmap_area); i++) {
		if ((i > 0) && (i % 4 == 0)) {
			if (i % 28 == 0) {
				printf("\n");
				printf("%02x", cbuf[i]);
			} else {
				printf(" %02x", cbuf[i]);
			}
		} else {
			printf("%02x", cbuf[i]);
		}
	}
	printf("\n");

	return;
}



/*==========================================================*/

int main(
	int	argc,				/* i  : 引数の個数		*/
	char	**argv)				/* i  : 引数の配列		*/
{
        int  i;
	int  fd;
	int  rd_size;
	int  start_sect;						/*P1020720*/
	int  mng_size;		/* バッファから読み込む管理領域のサイズ */
	char *buff;		/* ミラーリング管理領域を読み込むバッファ */
	char *tok;							/*P1020720*/
	int  offset;
	char command[256] = "parted ";					/*P1020720*/
	char *option =  " --script \"unit s print quit\"";		/*P1020720*/
	char parted_buf[256];						/*P1020720*/
	FILE *fp;							/*P1020720*/
	struct hvr_rplmng *mng_buf;
	struct hvr_dirty_record_area *dirty_area;
	struct hvr_mrmng_bitmap_area *bitmap_area;
	struct hvr_rplmng_area_all *rplmng_all;
        const int mng_slot_size = (15 * 1024 * 1024) / 10;  /* 管理領域一つあたりのサイズ 1.5MB */


	/* 引数が指定されなかった場合はエラーメッセージを出力し、
	 * 返り値1でコマンドを終了する
	 */
	if (argc <= 2) {
		printf("usage: hvrrplanaly VOL_NAME PART_NUMBER)\n");	/*P1020720*/
		printf("  example: hvrrplanaly /dev/nvmeXnY 1\n");	/*P1020720*/
		return (1);
	}

/*P1020720 begin*/
	/* partedコマンドで管理領域のあるパーティションの開始位置を取得し
	 * offset位置を計算する
	 */
	strcat(command, argv[1]);
	strcat(command, option);
	fp = popen(command,"r");
	if (fp == NULL){
		perror ("popen failed");
		return 1;
	}
	while(fgets(parted_buf, sizeof(parted_buf), fp) != NULL) {
		tok = strtok(parted_buf, " ");
		while( tok != NULL ){
			if (strcmp(tok, argv[2]) != 0){
				break;
			}
			tok = strtok(NULL, " ");
			start_sect = atoi(tok);
			break;
		}
	}
	offset = HVR_ROUND_UP(start_sect, HVR_SECTOR_1MB) * 512 + 131072;

	/* nvmeボリュームをオープンする */
        fd = open(argv[1], O_RDONLY);
/*P1020720 end*/
	/* openに失敗した場合はエラーメッセージを出力し、
	 * 返り値1でコマンドを終了する
	 */
	if (fd < 0) {
		printf("open failed:%s,%s\n", argv[1], strerror(errno));
		return (1);
	}

	/* ミラーリング管理領域の情報を格納するバッファを確保する */
	mng_size = sizeof(struct hvr_rplmng_area_all);
	buff = (char *) malloc(mng_size);
	if (buff == NULL) {
		printf("cannot allocate memory\n");
		return (1);
	}
	rplmng_all =  (struct hvr_rplmng_area_all *)buff;


	/* ファイルの終端まで管理テーブル情報を読み込み、表示する */
	for(i = 0; i < 9; i++) {
                printf("###SLOT[%d]#######################\n", i);
		/* バッファを0クリアする */
		memset(buff, 0, mng_size);

		/* 次の管理領域先頭位置までseek */
                lseek(fd, (mng_slot_size * i) + offset, SEEK_SET);

		// /* 1デバイスに対する読み込みサイズを決定する */
		// mng_size = MNG_SIZE_ME0101;
		// if ((mrrpt_hdr->flag & MRRPT_DIRTY_RECORD) ==
		//     MRRPT_DIRTY_RECORD) {
		// 	mng_size += DIRTY_SIZE_ME0106;
		// }
		// if ((mrrpt_hdr->flag & MRRPT_DIFF_BITMAP) ==
		//     MRRPT_DIFF_BITMAP) {
		// 	mng_size += BITMAP_SIZE_ME0106;
		// }

		rd_size = read(fd, rplmng_all, mng_size);
		if (rd_size != mng_size) {
			printf("ERR:Dumpfile size is too short.\n");
		 	break;
		}

		/* ミラーリング管理テーブルの出力 */
		mng_buf = (struct hvr_rplmng *)&(rplmng_all->rplmng);
		hsd_print_hsdrvl_mrmng(mng_buf);

		/* dirtyレコード領域の出力 */
		dirty_area = (struct hvr_dirty_record_area *)&(rplmng_all->dirty_area);
		prt_dirty(dirty_area, "**** dirty_record ******");
		printf("******************************************\n");

		/* リザーブ領域のAll 0クリアチェック */
		printf("**** Reserved **********\n");
		if (is_zeros(rplmng_all->reserved, sizeof(rplmng_all->reserved))) {
			printf("--OK. The reserved field is cleared to zero.\n");
		}
		else {
			printf("--NG. The reserved filed is **NOT** cleared to zero!!!\n");
		}
		printf("******************************************\n");

		/* 差分bitmap領域の出力 */
		bitmap_area = (struct hvr_mrmng_bitmap_area *)&(rplmng_all->bitmap);
		prt_bitmap(bitmap_area, "**** diff_bitmap *******");
		printf("******************************************\n");

		// /* 差分bitmap領域の出力 */
		// if ((mrrpt_hdr->flag & MRRPT_DIFF_BITMAP) ==
		//     MRRPT_DIFF_BITMAP) {
		// 	bitmap_buf = (struct hsdrvl_mrmng_bitmap_area *)
		// 	    (buff + mrrpt_hdr->bitmap_offset);
		// 	prt_bitmap(bitmap_buf, "**** diff_bitmap *******");
		// 	printf("******************************************\n");
		// }
	}

	free(buff);
	close(fd);

	return (0);
}
