#[derive(Default, Clone, Copy)]
pub struct Counts {
    pub buttons: u32,
    pub actions: u32,
    pub zero_area: u32,
}

#[derive(Default)]
pub struct Report {
    pub bounds: [Vec<[i32; 4]>; 2],
    pub container: bool,
    pub uia: Counts,
    pub msaa: Counts,
    pub complete: bool,
}

impl Report {
    pub fn unavailable(reason: &str) -> String {
        format!("source=none status=unavailable reason={reason}")
    }

    pub fn render(&self) -> String {
        // Источники могут описывать те же самые кнопки.
        let (source, counts) = if self.msaa.buttons > self.uia.buttons {
            ("msaa", self.msaa)
        } else {
            ("uia", self.uia)
        };
        let status = if counts.buttons > 0 {
            "observed"
        } else if self.complete {
            "empty"
        } else if self.container {
            return "source=win32 status=unknown".into();
        } else {
            return Self::unavailable("missing");
        };
        let mut line = format!(
            "source={source} status={status} buttons={} actions={} confirmed=0",
            counts.buttons, counts.actions
        );
        if source == "msaa" {
            line.push_str(&format!(" zero_area={}", counts.zero_area));
        }
        line
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn missing_unknown_and_empty_are_distinct() {
        let mut report = Report::default();
        assert_eq!(report.render(), Report::unavailable("missing"));
        report.container = true;
        assert_eq!(report.render(), "source=win32 status=unknown");
        report.complete = true;
        assert_eq!(
            report.render(),
            "source=uia status=empty buttons=0 actions=0 confirmed=0"
        );
    }

    #[test]
    fn overlapping_sources_do_not_confirm_ownership() {
        let mut report = Report::default();
        report.msaa.buttons = 2;
        report.msaa.actions = 1;
        report.uia.buttons = 1;
        assert_eq!(
            report.render(),
            "source=msaa status=observed buttons=2 actions=1 confirmed=0 zero_area=0"
        );
        report.uia = report.msaa;
        assert_eq!(
            report.render(),
            "source=uia status=observed buttons=2 actions=1 confirmed=0"
        );
    }
}
