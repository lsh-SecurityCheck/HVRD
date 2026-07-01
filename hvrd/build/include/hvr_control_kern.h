/* Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511 */
/* Hitachi Confidential */


#ifndef _HVR_HVR_CONTROL_KERN_H
#define _HVR_HVR_CONTROL_KERN_H

#include <linux/cdev.h>
#include "hvr_replication_device.h"

/* ボリューム(EBS)がレプリケーション用に有効化できる最大サイズ(32EB/blockサイズ)のマクロ定数 */
/*! 32*1024*1024*1024*1024*1024*1024/512で求めた値 */
/*! オーバーフロー対策のため、定数としている */
#define HVR_REPLI_MAX_ENABLE_SIZE	0x100000000000000

/* configオペレーションでレプリケーション用擬似デバイスを
 * 構成する際のhvdev(ローカル)、hvdev(リモート)を格納する構造体
 */
struct hvr_config_hvdev_list {
	struct hvr_vol_device	*hvdev1;			/*P1010560*/
	struct hvr_vol_device	*hvdev2;			/*P1010560*/
};

/* ドライバ操作用キャラクタデバイスの管理用構造体 */
struct hvr_drv_control_chrdev {
	dev_t hvrctl_devno;	/* /dev/hvrctlのデバイス番号 */
	struct cdev chrdev;	/* /dev/hvrctlのキャラクタデバイスの管理構造体 */
};

/*-----------------------------------------------------*/
/* /dev/hvrctlの各メソッド                             */
/*-----------------------------------------------------*/
int hvr_drvctl_open(struct inode *inode, struct file *filep);
int hvr_drvctl_release(struct inode *inode, struct file *filep);
ssize_t hvr_drvctl_read(struct file *filep, char __user *ubuf, size_t len, loff_t *off);
ssize_t hvr_drvctl_write(struct file *filep, const char __user *ubuf, size_t len, loff_t *off);
long hvr_drvctl_ioctl(struct file *filep, unsigned int cmd, unsigned long arg);

/*----------------------------------------------------------------*/
/* ドライバ全体のコントロール用キャラクタデバイスの作成・削除関数 */
/*----------------------------------------------------------------*/
int hvr_create_drv_control_chdev(void);
void hvr_release_drv_control_chdev(void);

/*P1010122 begin */
/*----------------------------------------------------------------*/
/* cgp制御用                                                      */
/*----------------------------------------------------------------*/
extern int hvr_habinit(void);
extern void hvr_habterm(void);

extern int hvr_hsdlctl_open(struct inode*, struct file*);
extern int hvr_hsdlctl_release(struct inode*, struct file*);
extern ssize_t hvr_hsdlctl_read(struct file*, char __user *, size_t, loff_t*);
extern ssize_t hvr_hsdlctl_write(struct file*, const char __user *, size_t, loff_t*);
extern int hvr_hsdlctl_parsecommand(char*, struct hvr_hsdlctl_cmdparam*);

extern int hvr_habregdev(int, char*);
extern int hvr_habunregdev(int, char*);
extern int hvr_habchdev_rw(struct hvr_cgpcntl*, int nw_check_skip);	/*P1021397*/
extern int hvr_habchdev_disable(struct hvr_cgpcntl*);
extern int hvr_habchdev(int, int, int);					/*P1021397*/
extern int hvr_hablsdev(char *, size_t, loff_t*);
extern int hvr_habsetcgp(int, int, int, int);
extern int hvr_hab_rpl_mng_io(struct hvr_vol_device *,unsigned long long ,char *,unsigned int);
extern void hvr_timeout_timer_handle(struct timer_list *htimer);
extern int hvr_check_hab_online_inprogress(struct hvr_cgpcntl *hcgp);
extern void hvr_hab_online_work(struct work_struct *w);	/*P1020726*/
extern void hvr_hab_online_wq_submit(struct hvr_rpl_device *hrdev);	/*P1020726*/
/*P1010122 end */
extern void hvr_habcgpcntl_work(struct work_struct *work);		/*P1020726*/
extern int hvr_get_cgpid_info_remote(char *rpl_name, int *cgpid, int *acc_status); /*P1021566*/


/*----------------------------------------------------------------*/
/* ioctl()の各メソッド                                            */
/*----------------------------------------------------------------*/
extern int hvr_repli_enable_main(struct hvr_vol_device *hvdev,
				 struct hvr_repli_enable_arg *karg,
				 int flags, int from_delete);
extern int hvr_ioctl_repli_enable(void __user *arg);
extern int hvr_repli_rplmng_alloc(struct hvr_vol_device *hvdev);
extern void hvr_repli_init_rplmng_header(struct hvr_rplmng_header *header_ptr);
extern int hvr_repli_create_main(struct hvr_repli_create_arg *arg_ptr,
				 char *iobuf_ptr,
				 struct hvr_vol_device *vol0_device_ptr,
				 struct hvr_vol_device *vol1_device_ptr);
extern int hvr_repli_create_main_2vol(struct hvr_repli_create_arg *arg_ptr,	/*P1020852*/
				 char *iobuf_ptr,				/*P1020852*/
				 struct hvr_vol_device *vol0_device_ptr,	/*P1020852*/
				 struct hvr_vol_device *vol1_device_ptr);	/*P1020852*/
extern int hvr_ioctl_repli_create(void __user * arg);
extern int hvr_repli_online_main(struct hvr_rpl_device *hrdev,
				 struct hvr_repli_online_arg *karg);
extern int hvr_repli_reonline_main(struct hvr_repli_online_arg *karg);	/*P1021203*/
extern int hvr_ioctl_repli_online(void __user *arg);
extern int hvr_repli_add_main(struct hvr_repli_add_arg *arg_ptr,
				 struct hvr_rpl_device	*hvrR_ptr,
				 struct hvr_vol_device	*hvdev_ptr,
				 char *iobuf_ptr);
extern int hvr_ioctl_repli_add(void __user * arg);
extern int hvr_ioctl_add_remove_self_data_set(
				struct hvr_rpl_device *hrdev,
				struct hvr_vol_device *hvdev,
				int	type);


struct hvr_vol_device *hvr_search_pair_hvdev_to_config_repli(
				struct hvr_vol_device	*hvdev,
				int 			*config_count,	/*P1021475*/
				int			config_type);	/*P1021475*//*P1021501*/
struct hvr_rplmng *hvr_check_valid_rplmng(struct hvr_vol_device *hvdev,
					  char *iobuf);
extern int hvr_config_rpl_device_all_nolock(void);
extern int hvr_config_rpl_device_all(void);
extern int hvr_config_vdev_all(int is_reconnect);		/*P1021314*/
extern int hvr_repli_config_main(struct hvr_repli_config_arg *karg);
extern int hvr_repli_reconnect_config_main(struct hvr_repli_config_arg *karg);	/*P1021203*/
extern int hvr_repli_unconfig_main(struct hvr_repli_config_arg *karg,	/*P1010118*/
				   struct hvr_rpl_device *hvrR_ptr);	/*P1010118*/
extern int hvr_ioctl_repli_config(void __user * arg);
extern int hvr_ioctl_repli_reconnect_config(void __user * arg);	/*P1021203*/
/*P1010118 begin */
extern int hvr_repli_rstatus(struct hvr_rpl_device *hvrR_ptr,
			     struct hvr_repli_status_arg *karg);
extern int hvr_repli_vstatus(struct hvr_vol_device *hvrR_ptr,
			     struct hvr_repli_status_arg *karg);
extern int hvr_ioctl_repli_status(void __user * arg);

extern int hvr_repli_devlist(struct hvr_repli_devlist *karg);
extern int hvr_ioctl_repli_list(void __user * arg);

extern int hvr_repli_disable_main(struct hvr_vol_device *hvdev,
				 struct hvr_repli_enable_arg *karg);
extern int hvr_repli_disable_main_remote(struct hvr_vol_device *hvdev,
				 struct hvr_connection	*conn,
				 struct hvr_repli_enable_arg *karg);

extern int hvr_repli_delete_main(struct hvr_repli_create_arg *arg_ptr,
				 struct hvr_rpl_device *hvrR_ptr,	 /*P1021411*/
				 enum hvr_cluster_stat	save_clst_stat); /*P1021411*/

extern int hvr_repli_remove_main(struct hvr_repli_add_arg *arg_ptr,
				 struct hvr_rpl_device	*hvrR_ptr,
				 struct hvr_vol_device	*remove_hvdev_ptr,
				 char *iobuf_ptr);

extern int hvr_repli_offline_main(struct hvr_rpl_device *hvrR_ptr,
				 struct hvr_repli_online_arg *karg);
/*P1010118 end */

extern int hvr_ioctl_cluster_activate(void __user * arg);
extern void hvr_cluster_set_activating(void);	/*P1021258*//*P1021494*/
extern void hvr_cluster_unset_activating(void);	/*P1021258*//*P1021494*/
/*P1010118 begin */
extern int hvr_cluster_deactivate(
		struct hvr_clu_deactivate_arg *karg);
extern int hvr_ioctl_cluster_deactivate(void __user * arg);
extern int hvr_ioctl_cluster_status(void __user * arg);
extern int hvr_ioctl_cluster_list(void __user * arg);
extern int hvr_ioctl_cluster_reconnect(void __user * arg);	/*P1021203*/
extern int hvr_cluster_reconnect(				/*P1021203*/
		struct hvr_clu_reconnect_arg *karg);		/*P1021203*/
extern int hvr_cluster_reconnect_end(				/*P1021203*/
		struct hvr_clu_reconnect_arg *karg);		/*P1021203*/
extern int hvr_ioctl_devctl_blockade(void __user * arg);
extern int hvr_devctl_unblk_conv_dirty_to_bitmap(		/*P1021193*/
	struct hvr_rpl_device	*hrdev,				/*P1021193*//*P1021400*/
	int always_stale);					/*P1021400*/

extern int hvr_ioctl_perf_start(void __user * arg);
extern int hvr_ioctl_perf_get(void __user * arg);

/*P1010118 end */

extern int hvr_ioctl_setalias(void __user * arg);

/*P1010123 begin */
extern int hvr_ioctl_single_open(void __user *arg);
extern int hvr_ioctl_repli_sync(void __user *arg);

extern int hvr_repli_sync_main(struct hvr_repli_sync_arg *arg_ptr,
			       struct hvr_rpl_device *hrdev);

extern int hvr_ioctl_repli_userdata_io_read(
    struct hvr_vol_device *hvdev, unsigned long long lba,
    struct page *buffer_pages, unsigned int buffer_size,
    unsigned int write_size, enum dma_data_direction direct, int opt);

extern int hvr_ioctl_repli_userdata_io_write(
    struct hvr_rpl_device *hrdev, unsigned long long lba,
    struct page *buffer_pages, unsigned int buffer_size,
    unsigned int write_size, enum dma_data_direction direct, int opt);

extern int hvr_send_start_sync(struct hvr_repli_sync_arg *karg);
/*P1010123 end */

/*P1021040 begin*/
extern int hvr_search_unmatch_data_lba(struct hvr_rpl_device *hrdev,
    unsigned char *bitmap, unsigned long long *lba,
    unsigned long *bit_num, int *byte, int *bit);

extern int hvr_sync_bitmap_update(struct hvr_rpl_device *hrdev,
    struct hvr_vol_device *src_device_ptr, int update_top_byte,
    int update_last_byte,					/*P1021383*/
    unsigned long update_bit_count, unsigned long long rplmng_lba_sync,
    unsigned long *spinlock_flag);				/*P1021134*/
/*P1021040 end*/

/*P1020690 begin */
extern int hvr_repli_stale_main(struct hvr_repli_stale_arg *arg_ptr,
				struct hvr_rpl_device *hrdev,
				char *mng_iobuf_ptr);
extern int hvr_ioctl_repli_stale(void __user *arg);
/*P1020690 end */
/*P1020695 begin*/
extern int hvr_rplmng_remote_alloc_request(
				struct hvr_vol_device *hvdev,
				struct hvr_rplmng *mngptr,
				char *mngbuf);
/*P1020695 end*/

int hvr_wait_for_vol_write_completion(struct hvr_rpl_device *hrdev);	/*P1020726*/
int hvr_refresh_rpl_dev_ioseq(	struct hvr_rpl_device *hrdev,		/*P1020726*/
				struct hvr_repli_online_arg *arg);	/*P1020726*/

/*P1010125 begin */
extern int hvr_setparam_vol_main(struct hvr_vol_device *hrdev,
				 struct hvr_param_setparam_arg *karg);
extern int hvr_setparam_rpl_main(struct hvr_rpl_device *hrdev,
				 struct hvr_param_setparam_arg *karg);
extern int hvr_ioctl_setparam(void __user * arg);
/*P1010125 end */
/*P1010131 begin */
extern int hvr_lsparam_rpl_main(struct hvr_rpl_device *hrdev,
				 struct hvr_param_lsparam_arg *karg);
extern int hvr_ioctl_lsparam(void __user * arg);
/*P1010131 end */

extern int hvr_ioctl_vol_lsalias(void __user * arg);	/*P1010119*/
#endif /* _HVR_HVR_CONTROL_KERN_H */

/*P1021210 begin*/
extern int hvr_issue_async_copy_io(struct hvr_vol_device *hvdev, 
			unsigned long long read_lba, 
			unsigned long long write_lba, 
			int iosize);
extern void hvr_drain_inflight_copy_ios(struct hvr_vol_device *hvdev);
extern bool hvr_check_noexist_overlap_rcmnd(struct hvr_rpl_device *hrdev);	/*P1021388*/

/*P1021210 end*/
/*P1021130 begin*/
extern void hvr_init_async_copy_ctx(struct hvr_async_copy_io_context *ctx);
extern bool hvr_check_overlap_async(
	unsigned long long lba, 
	int iosize, 
	struct hvr_rpl_device *hrdev);
/*P1021130 end*/
extern int hvr_is_operationally_online(int rc);		/*P1021582*/
extern int hvr_is_operationally_reonline(int rc);	/*P1021582*/
