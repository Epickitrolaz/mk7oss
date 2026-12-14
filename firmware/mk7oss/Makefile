include $(TOPDIR)/rules.mk

PKG_NAME:=mk7oss
PKG_VERSION:=2.1.3
PKG_RELEASE:=1
PKG_LICENSE:=GPL-2.0-or-later
PKG_MAINTAINER:=MK7OSS

include $(INCLUDE_DIR)/package.mk

define Package/mk7oss
  SECTION:=utils
  CATEGORY:=Utilities
  TITLE:=WiFi Pineapple MK7 userspace
  DEPENDS:=+libpthread
endef

define Package/mk7oss/description
 Lightweight C reimplementation of the WiFi Pineapple MK7 userspace:
 control plane, PineAP engine, recon, CLI and React web UI.
endef

define Build/Prepare
	mkdir -p $(PKG_BUILD_DIR)
	$(CP) ./src/. $(PKG_BUILD_DIR)/
endef

define Build/Compile
	$(TARGET_CC) $(TARGET_CPPFLAGS) $(TARGET_CFLAGS) \
		-D_GNU_SOURCE -D_FILE_OFFSET_BITS=64 \
		-I$(PKG_BUILD_DIR)/vendor \
		-DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OMIT_DEPRECATED \
		-o $(PKG_BUILD_DIR)/mk7d \
		$(PKG_BUILD_DIR)/*.c $(PKG_BUILD_DIR)/vendor/sqlite3.c \
		$(TARGET_LDFLAGS) -lpthread -lm
	$(STRIP) $(PKG_BUILD_DIR)/mk7d
endef

define Package/mk7oss/install
	$(INSTALL_DIR) $(1)/usr/sbin
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/mk7d $(1)/usr/sbin/mk7d
	ln -sf mk7d $(1)/usr/sbin/pineapd
	$(INSTALL_DIR) $(1)/usr/bin
	ln -sf ../sbin/mk7d $(1)/usr/bin/mk7
	ln -sf ../sbin/mk7d $(1)/usr/bin/pineapple
	$(INSTALL_DIR) $(1)/usr/share/mk7oss/ui
	$(CP) ./files/usr/share/mk7oss/ui/. $(1)/usr/share/mk7oss/ui/
	$(INSTALL_DIR) $(1)/etc/init.d
	$(INSTALL_BIN) ./files/etc/init.d/mk7d $(1)/etc/init.d/mk7d
	$(INSTALL_BIN) ./files/etc/init.d/pineapd $(1)/etc/init.d/pineapd
	$(INSTALL_BIN) ./files/etc/init.d/mk7oss-defaults $(1)/etc/init.d/mk7oss-defaults
	$(INSTALL_DIR) $(1)/etc/rc.d
	ln -sf ../init.d/mk7oss-defaults $(1)/etc/rc.d/S18mk7oss-defaults
	$(INSTALL_DIR) $(1)/etc/uci-defaults
	$(INSTALL_BIN) ./files/etc/uci-defaults/95-mk7oss $(1)/etc/uci-defaults/95-mk7oss
	$(INSTALL_DIR) $(1)/etc/config
	$(INSTALL_CONF) ./files/etc/config/pineap $(1)/etc/config/pineap
	$(INSTALL_CONF) ./files/etc/config/fstab $(1)/etc/config/fstab
	$(INSTALL_DIR) $(1)/etc/pineapple
	$(CP) ./files/etc/pineapple/. $(1)/etc/pineapple/
endef

$(eval $(call BuildPackage,mk7oss))
