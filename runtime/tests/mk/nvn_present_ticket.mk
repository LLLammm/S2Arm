# 上屏票号环（窗口序号 → 后端全局票号）：graphics/nvn/tests/t_nvn_present_ticket.c，纯 C、不碰 Metal
NATIVE_TEST_OWN += nvn_present_ticket
$(BUILD)/tests/t_nvn_present_ticket: graphics/nvn/tests/t_nvn_present_ticket.c graphics/nvn/gfx/nvn/nvn_present_ticket.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -std=gnu11 -o $@ graphics/nvn/tests/t_nvn_present_ticket.c
.PHONY: native-test-nvn_present_ticket
native-test-nvn_present_ticket: $(BUILD)/tests/t_nvn_present_ticket
	$(BUILD)/tests/t_nvn_present_ticket
TEST_TARGETS += native-test-nvn_present_ticket
