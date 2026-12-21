async function loadEmployees() {
    try {
        const response = await fetch('/api/employees');

        if (!response.ok) {
            throw new Error('Unable to load employees');
        }

        const employees = await response.json();

        renderEmployees(employees);

    } catch (error) {
        console.error(error);
    }
}