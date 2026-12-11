import opm_embedded

def run(ecl_state, schedule, report_step, summary_state, actionx_callback):
	# The well name '?' means the matched wells: opm_embedded.action_matches,
	# or the matched_wells argument when it is given.
	udq_assign = """
	UDQ
		ASSIGN WUBHP '?' {} /
	/
	"""
	if (report_step == 2):
		# Set once, then a plain call: '?' means the wells in action_matches (P1).
		opm_embedded.action_matches = ["P1"]
		schedule.insert_keywords(udq_assign.format(99))
	if (report_step == 3):
		# matched_wells wins over action_matches for this call only: P2 gets 98, P1 keeps 99.
		opm_embedded.action_matches = ["P1"]
		schedule.insert_keywords(udq_assign.format(98), matched_wells=["P2"])
	if (report_step == 4):
		# Nothing set: PyRunModule::run reset action_matches to [], so '?' means no wells.
		schedule.insert_keywords(udq_assign.format(97))
