# SPDX-License-Identifier: BSD-3-Clause
include $(TOPDIR)/rules.mk

PKG_NAME:=jisr
PKG_VERSION:=0.51.0
PKG_RELEASE:=1
PKG_LICENSE:=BSD-3-Clause
JISR_ROOT:=$(realpath $(CURDIR)/../..)
PKG_FILE_DEPENDS:=$(JISR_ROOT)/src

include $(INCLUDE_DIR)/package.mk

define Package/jisr
  SECTION:=net
  CATEGORY:=Network
  TITLE:=Jisr CAPWAP agent
  DEPENDS:=+libmbedtls
endef

define Package/jisr/conffiles
/etc/config/jisr
endef

define Build/Prepare
	$(INSTALL_DIR) $(PKG_BUILD_DIR)
	$(CP) $(JISR_ROOT)/src $(PKG_BUILD_DIR)/
endef

define Build/Compile
	$(TARGET_CC) $(TARGET_CPPFLAGS) $(TARGET_CFLAGS) -std=gnu11 \
		-DJISR_DTLS -DJISR_VERSION='"$(PKG_VERSION)"' \
		$(PKG_BUILD_DIR)/src/*.c $(TARGET_LDFLAGS) \
		-lmbedtls -lmbedx509 -lmbedcrypto -o $(PKG_BUILD_DIR)/jisrd
endef

define Package/jisr/install
	$(INSTALL_DIR) $(1)/usr/sbin $(1)/etc/init.d $(1)/etc/config
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/jisrd $(1)/usr/sbin/
	$(INSTALL_BIN) ./jisr.init $(1)/etc/init.d/jisr
	$(INSTALL_CONF) ./jisr.config $(1)/etc/config/jisr
endef

$(eval $(call BuildPackage,jisr))
